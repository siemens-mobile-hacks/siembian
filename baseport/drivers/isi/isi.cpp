#include "isi.h"

// The ISI router of the modem model: requests from the ISC channels go to the kernel server of their resource, to
// the channel that serves it, or get COMM_SERVICE_NOT_IDENTIFIED_RESP as from a modem without that service;
// replies go to the channel that asked, indications to the channels subscribed to them. Everything runs in the
// router's thread, in the order the requests came; the router mutex keeps a channel from closing while a frame is
// handed to it.
const TInt KIsiMaxEndpoints = 64;
const TInt KIsiMaxServedResources = 16;
const TInt KIsiMaxSubscriptions = 512;
const TInt KIsiResources = 256;
const TInt KIsiThreadPriority = 27;
const TUint8 KPnDevHost = 0x00;
const TUint8 KPnDevSos = 0x6C;
const TUint8 KCommonMessage = 0xF0;
const TUint8 KCommServiceNotIdentifiedResp = 0x01;
_LIT(KIsiThreadName, "IsiRouter");
_LIT(KIsiMutexName, "IsiRouter");

struct TIsiEndpointEntry {
	MIsiEndpoint* iEndpoint;
	TInt iObject;
	TBuf8<KIsiMaxServedResources> iServed;
};

struct TIsiSubscription {
	MIsiEndpoint* iEndpoint;
	TUint8 iResource;
	TUint8 iMessage;
};

class DIsiRouter : public DBase {
public:
	DIsiRouter();
	TInt Create();
	TInt Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8& aServedResources);
	void Detach(MIsiEndpoint* aEndpoint);
	TInt Subscribe(MIsiEndpoint* aEndpoint, const TDesC8& aIndications);
	TInt Send(MIsiEndpoint* aEndpoint, const TDesC8& aFrame);
	void Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData);
	void NotIdentified(const TIsiFrame& aRequest);
	void Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData);
private:
	static void RequestDfc(TAny* aRouter);
	void HandleRequests();
	void Route(TIsiFrame* aRequest);
	TIsiEndpointEntry* FindByObject(TInt aObject);
	TIsiEndpointEntry* FindServing(TUint8 aResource);
	void Deliver(TIsiEndpointEntry& aEntry, TIsiFrame* aFrame);
	void Lock();
	void Unlock();
public:
	MIsiServer* iServers[KIsiResources];
	TDynamicDfcQue* iDfcQ;
private:
	DMutex* iMutex;
	TDfc iRequestDfc;
	NFastMutex iQueueLock;
	TIsiFrame* iRequestHead;
	TIsiFrame* iRequestTail;
	TIsiEndpointEntry iEndpoints[KIsiMaxEndpoints];
	TIsiSubscription iSubscriptions[KIsiMaxSubscriptions];
	TInt iSubscriptionCount;
};

static DIsiRouter* TheIsiRouter;

static TIsiFrame* NewFrame() {
	NKern::ThreadEnterCS();
	TIsiFrame* frame = static_cast<TIsiFrame*>(Kern::Alloc(sizeof(TIsiFrame)));
	NKern::ThreadLeaveCS();
	return frame;
}

static void FreeFrame(TIsiFrame* aFrame) {
	NKern::ThreadEnterCS();
	Kern::Free(aFrame);
	NKern::ThreadLeaveCS();
}

static void SetLength(TIsiFrame& aFrame) {
	TInt rest = aFrame.iLength - EIsiReceiverObject;
	aFrame.iData[EIsiLength] = rest & 0xFF;
	aFrame.iData[EIsiLength + 1] = rest >> 8;
}

DIsiRouter::DIsiRouter()
	: iRequestDfc(RequestDfc, this, 0) {
}

TInt DIsiRouter::Create() {
	TInt r = Kern::MutexCreate(iMutex, KIsiMutexName, KMutexOrdGeneral0);
	if (r != KErrNone)
		return r;
	r = Kern::DynamicDfcQCreate(iDfcQ, KIsiThreadPriority, KIsiThreadName);
	if (r != KErrNone)
		return r;
	iRequestDfc.SetDfcQ(iDfcQ);
	return KErrNone;
}

void DIsiRouter::Lock() {
	NKern::ThreadEnterCS();
	Kern::MutexWait(*iMutex);
}

void DIsiRouter::Unlock() {
	Kern::MutexSignal(*iMutex);
	NKern::ThreadLeaveCS();
}

TInt DIsiRouter::Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8& aServedResources) {
	if (aServedResources.Length() > KIsiMaxServedResources)
		return KErrArgument;
	Lock();
	TIsiEndpointEntry* entry = FindByObject(-1);
	if (entry != NULL) {
		entry->iEndpoint = aEndpoint;
		entry->iObject = aObject;
		entry->iServed = aServedResources;
	}
	Unlock();
	return entry != NULL ? KErrNone : KErrOverflow;
}

void DIsiRouter::Detach(MIsiEndpoint* aEndpoint) {
	Lock();
	for (TInt i = 0; i < KIsiMaxEndpoints; ++i) {
		if (iEndpoints[i].iEndpoint == aEndpoint) {
			iEndpoints[i].iEndpoint = NULL;
			iEndpoints[i].iObject = -1;
		}
	}
	TInt kept = 0;
	for (TInt i = 0; i < iSubscriptionCount; ++i) {
		if (iSubscriptions[i].iEndpoint != aEndpoint)
			iSubscriptions[kept++] = iSubscriptions[i];
	}
	iSubscriptionCount = kept;
	Unlock();
}

// The list is (resource, message id) pairs
TInt DIsiRouter::Subscribe(MIsiEndpoint* aEndpoint, const TDesC8& aIndications) {
	TInt r = KErrNone;
	Lock();
	for (TInt i = 0; i + 1 < aIndications.Length(); i += 2) {
		if (iSubscriptionCount == KIsiMaxSubscriptions) {
			r = KErrOverflow;
			break;
		}
		TIsiSubscription& subscription = iSubscriptions[iSubscriptionCount++];
		subscription.iEndpoint = aEndpoint;
		subscription.iResource = aIndications[i];
		subscription.iMessage = aIndications[i + 1];
	}
	Unlock();
	return r;
}

// A request leaves the channel as the APE sends it: from the Symbian device and the channel's object
TInt DIsiRouter::Send(MIsiEndpoint* aEndpoint, const TDesC8& aFrame) {
	if (aFrame.Length() < KIsiHeaderSize || aFrame.Length() > KIsiMaxFrame)
		return KErrArgument;
	Lock();
	TIsiEndpointEntry* sender = NULL;
	for (TInt i = 0; i < KIsiMaxEndpoints && sender == NULL; ++i) {
		if (iEndpoints[i].iEndpoint == aEndpoint)
			sender = &iEndpoints[i];
	}
	TInt object = sender != NULL ? sender->iObject : -1;
	Unlock();
	if (object < 0)
		return KErrNotReady;

	TIsiFrame* frame = NewFrame();
	if (frame == NULL)
		return KErrNoMemory;
	frame->iNext = NULL;
	frame->iLength = aFrame.Length();
	memcpy(frame->iData, aFrame.Ptr(), frame->iLength);
	frame->iData[EIsiSenderDevice] = KPnDevSos;
	frame->iData[EIsiSenderObject] = object;
	SetLength(*frame);

	NKern::FMWait(&iQueueLock);
	if (iRequestTail != NULL)
		iRequestTail->iNext = frame;
	else
		iRequestHead = frame;
	iRequestTail = frame;
	NKern::FMSignal(&iQueueLock);
	iRequestDfc.Enque();
	return KErrNone;
}

void DIsiRouter::RequestDfc(TAny* aRouter) {
	static_cast<DIsiRouter*>(aRouter)->HandleRequests();
}

void DIsiRouter::HandleRequests() {
	for (;;) {
		NKern::FMWait(&iQueueLock);
		TIsiFrame* request = iRequestHead;
		if (request != NULL) {
			iRequestHead = request->iNext;
			if (iRequestHead == NULL)
				iRequestTail = NULL;
		}
		NKern::FMSignal(&iQueueLock);
		if (request == NULL)
			return;
		Route(request);
	}
}

void DIsiRouter::Route(TIsiFrame* aRequest) {
	TUint8 resource = aRequest->iData[EIsiResource];
	if (iServers[resource] != NULL) {
		iServers[resource]->HandleRequest(*aRequest);
		FreeFrame(aRequest);
		return;
	}
	Lock();
	TIsiEndpointEntry* server = FindServing(resource);
	if (server != NULL) {
		aRequest->iData[EIsiReceiverDevice] = KPnDevSos;
		aRequest->iData[EIsiReceiverObject] = server->iObject;
		Deliver(*server, aRequest);
	}
	Unlock();
	if (server != NULL)
		return;
	NotIdentified(*aRequest);
	FreeFrame(aRequest);
}

void DIsiRouter::NotIdentified(const TIsiFrame& aRequest) {
	TBuf8<6> notIdentified;
	notIdentified.SetLength(notIdentified.MaxLength());
	notIdentified.FillZ();
	notIdentified[0] = KCommServiceNotIdentifiedResp;
	notIdentified[1] = aRequest.iData[EIsiMessage];
	Reply(aRequest, KCommonMessage, notIdentified);
}

TIsiEndpointEntry* DIsiRouter::FindByObject(TInt aObject) {
	for (TInt i = 0; i < KIsiMaxEndpoints; ++i) {
		TBool free = iEndpoints[i].iEndpoint == NULL;
		if (aObject < 0 ? free : (!free && iEndpoints[i].iObject == aObject))
			return &iEndpoints[i];
	}
	return NULL;
}

TIsiEndpointEntry* DIsiRouter::FindServing(TUint8 aResource) {
	for (TInt i = 0; i < KIsiMaxEndpoints; ++i) {
		if (iEndpoints[i].iEndpoint != NULL && iEndpoints[i].iServed.Locate(aResource) != KErrNotFound)
			return &iEndpoints[i];
	}
	return NULL;
}

// Called with the router mutex held; the endpoint takes the frame
void DIsiRouter::Deliver(TIsiEndpointEntry& aEntry, TIsiFrame* aFrame) {
	aFrame->iNext = NULL;
	aEntry.iEndpoint->Deliver(aFrame);
}

void DIsiRouter::Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData) {
	TIsiFrame* frame = NewFrame();
	if (frame == NULL)
		return;
	TInt length = Min(KIsiHeaderSize + aData.Length(), KIsiMaxFrame);
	frame->iLength = length;
	frame->iData[EIsiMedia] = 0;
	frame->iData[EIsiReceiverDevice] = aRequest.iData[EIsiSenderDevice];
	frame->iData[EIsiSenderDevice] = KPnDevHost;
	frame->iData[EIsiResource] = aRequest.iData[EIsiResource];
	frame->iData[EIsiReceiverObject] = aRequest.iData[EIsiSenderObject];
	frame->iData[EIsiSenderObject] = aRequest.iData[EIsiReceiverObject];
	frame->iData[EIsiTransaction] = aRequest.iData[EIsiTransaction];
	frame->iData[EIsiMessage] = aMessage;
	memcpy(frame->iData + EIsiData, aData.Ptr(), length - KIsiHeaderSize);
	SetLength(*frame);
	Lock();
	TIsiEndpointEntry* entry = FindByObject(aRequest.iData[EIsiSenderObject]);
	if (entry != NULL)
		Deliver(*entry, frame);
	Unlock();
	if (entry == NULL)
		FreeFrame(frame);
}

void DIsiRouter::Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData) {
	TInt length = Min(KIsiHeaderSize + aData.Length(), KIsiMaxFrame);
	Lock();
	for (TInt i = 0; i < iSubscriptionCount; ++i) {
		TIsiSubscription& subscription = iSubscriptions[i];
		if (subscription.iResource != aResource || subscription.iMessage != aMessage)
			continue;
		TIsiEndpointEntry* entry = NULL;
		for (TInt e = 0; e < KIsiMaxEndpoints && entry == NULL; ++e) {
			if (iEndpoints[e].iEndpoint == subscription.iEndpoint)
				entry = &iEndpoints[e];
		}
		TIsiFrame* frame = entry != NULL ? NewFrame() : NULL;
		if (frame == NULL)
			continue;
		frame->iLength = length;
		memclr(frame->iData, KIsiHeaderSize);
		frame->iData[EIsiReceiverDevice] = KPnDevSos;
		frame->iData[EIsiSenderDevice] = KPnDevHost;
		frame->iData[EIsiResource] = aResource;
		frame->iData[EIsiReceiverObject] = entry->iObject;
		frame->iData[EIsiMessage] = aMessage;
		memcpy(frame->iData + EIsiData, aData.Ptr(), length - KIsiHeaderSize);
		SetLength(*frame);
		Deliver(*entry, frame);
	}
	Unlock();
}

TInt IsiRouter::Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8& aServedResources) {
	return TheIsiRouter->Attach(aEndpoint, aObject, aServedResources);
}

void IsiRouter::Detach(MIsiEndpoint* aEndpoint) {
	TheIsiRouter->Detach(aEndpoint);
}

TInt IsiRouter::Subscribe(MIsiEndpoint* aEndpoint, const TDesC8& aIndications) {
	return TheIsiRouter->Subscribe(aEndpoint, aIndications);
}

TInt IsiRouter::Send(MIsiEndpoint* aEndpoint, const TDesC8& aFrame) {
	return TheIsiRouter->Send(aEndpoint, aFrame);
}

void IsiRouter::Register(TUint8 aResource, MIsiServer* aServer) {
	TheIsiRouter->iServers[aResource] = aServer;
}

void IsiRouter::Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData) {
	TheIsiRouter->Reply(aRequest, aMessage, aData);
}

void IsiRouter::NotIdentified(const TIsiFrame& aRequest) {
	TheIsiRouter->NotIdentified(aRequest);
}

TDfcQue* IsiRouter::DfcQ() {
	return TheIsiRouter->iDfcQ;
}

void IsiRouter::Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData) {
	TheIsiRouter->Indicate(aResource, aMessage, aData);
}

void IsiRouter::Free(TIsiFrame* aFrame) {
	FreeFrame(aFrame);
}

DECLARE_STANDARD_EXTENSION() {
	DIsiRouter* router = new DIsiRouter;
	if (router == NULL)
		return KErrNoMemory;
	TInt r = router->Create();
	if (r != KErrNone)
		return r;
	TheIsiRouter = router;
	r = MtcStart();
	if (r == KErrNone)
		r = NameServiceStart();
	if (r == KErrNone)
		r = PhoneInfoStart();
	if (r == KErrNone)
		r = EnergyStart();
	if (r == KErrNone)
		r = LightsStart();
	if (r == KErrNone)
		r = AccessoryStart();
	if (r == KErrNone)
		r = IscInstallDevices();
	return r;
}
