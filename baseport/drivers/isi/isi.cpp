#include <kernel/kern_priv.h>
#include <audioengine.h>
#include "isi.h"

// The ISI router of the modem model: requests from the ISC channels go to the kernel server of their resource, to
// the channel that serves it, or get COMM_SERVICE_NOT_IDENTIFIED_RESP as from a modem without that service;
// replies go to the channel that asked, indications to the channels subscribed to them. The requests for one resource
// run in one thread, in the order they came; the router mutex keeps a channel from closing while a frame is handed
// to it.
const TInt KIsiMaxServedResources = 16;
const TInt KIsiMaxSubscriptions = 512;
const TInt KIsiResources = 256;
const TInt KIsiThreadPriority = 27;
const TInt KTelephonyThreadPriority = 26;
const TInt KUsbPhonetLinkObject = 0x2C;
const TUint8 KPnDevHost = 0x00;
const TUint8 KPnDevPc = 0x10;
const TUint8 KPnDevSos = 0x6C;
const TUint8 KCommonMessage = 0xF0;
const TUint8 KCommServiceNotIdentifiedResp = 0x01;
_LIT(KIsiThreadName, "IsiRouter");
_LIT(KTelephonyThreadName, "IsiTelephony");
_LIT(KIsiMutexName, "IsiRouter");

struct TIsiEndpointEntry {
	MIsiEndpoint* iEndpoint;
	TInt iObject;
	TUint iSession;
	TBuf8<KIsiMaxServedResources> iServed;
};

struct TIsiSubscription {
	TUint8 iObject;
	TUint8 iResource;
	TUint8 iMessage;
	TBool iInitialSent;
};

struct TIsiServerEntry {
	MIsiServer* iServer;
	TIsiThread iThread;
};

// The requests waiting for one thread
class TIsiQueue {
public:
	explicit TIsiQueue(TDfcFn aHandler);
	TInt Create(TInt aPriority, const TDesC& aName);
	void SetDfcQ(TDfcQue* aQueue);
	void Add(TIsiFrame* aFrame);
	TIsiFrame* Take();
	TDfcQue* iDfcQ;
private:
	TDfc iDfc;
	NFastMutex iLock;
	TIsiFrame* iHead;
	TIsiFrame* iTail;
};

class DIsiRouter : public DBase {
public:
	DIsiRouter();
	TInt Create();
	TInt Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8* aServedResources);
	void Detach(MIsiEndpoint* aEndpoint);
	TBool IsAttached(const TIsiFrame& aRequest);
	TInt Subscribe(MIsiEndpoint* aEndpoint, const TDesC8& aIndications);
	TInt Send(MIsiEndpoint* aEndpoint, const TDesC8& aFrame);
	TBool Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData, TIsiCommit aCommit = NULL);
	TBool SendToSender(const TIsiFrame& aRequest, TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData, TIsiCommit aCommit, TInt aQueueLimit = 0);
	void NotIdentified(const TIsiFrame& aRequest);
	void Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData, TIsiDelivery aDelivery);
private:
	static void RouteRequests(TAny* aQueue);
	static void HandleRequests(TAny* aQueue);
	void HandleRequest(TIsiFrame* aRequest);
	void Route(TIsiFrame* aRequest);
	void SendToComputer(TIsiFrame* aFrame);
	TIsiEndpointEntry* FindSession(MIsiEndpoint* aEndpoint);
	TIsiEndpointEntry* FindServing(TUint8 aResource);
	void Deliver(TIsiEndpointEntry& aEntry, TIsiFrame* aFrame);
	void Lock();
	void Unlock();
public:
	TIsiServerEntry iServers[KIsiResources];
	TIsiQueue iRequests;
	TIsiQueue iTelephony;
	TIsiQueue iAudio;
private:
	DMutex* iMutex;
	TIsiEndpointEntry iEndpoints[KIsiMaxEndpoints];
	TIsiSubscription iSubscriptions[KIsiMaxSubscriptions];
	TInt iSubscriptionCount;
	TUint iLastSession;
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
	memclr(aFrame->iData, aFrame->iLength);
	Kern::Free(aFrame);
	NKern::ThreadLeaveCS();
}

static void SetLength(TIsiFrame& aFrame) {
	TInt rest = aFrame.iLength - EIsiReceiverObject;
	aFrame.iData[EIsiLength] = rest & 0xFF;
	aFrame.iData[EIsiLength + 1] = rest >> 8;
}

TIsiQueue::TIsiQueue(TDfcFn aHandler)
	: iDfc(aHandler, this, 0) {
}

TInt TIsiQueue::Create(TInt aPriority, const TDesC& aName) {
	TDynamicDfcQue* queue;
	TInt r = Kern::DynamicDfcQCreate(queue, aPriority, aName);
	if (r == KErrNone)
		SetDfcQ(queue);
	return r;
}

void TIsiQueue::SetDfcQ(TDfcQue* aQueue) {
	iDfcQ = aQueue;
	iDfc.SetDfcQ(aQueue);
}

void TIsiQueue::Add(TIsiFrame* aFrame) {
	aFrame->iNext = NULL;
	NKern::FMWait(&iLock);
	if (iTail != NULL)
		iTail->iNext = aFrame;
	else
		iHead = aFrame;
	iTail = aFrame;
	NKern::FMSignal(&iLock);
	iDfc.Enque();
}

TIsiFrame* TIsiQueue::Take() {
	NKern::FMWait(&iLock);
	TIsiFrame* frame = iHead;
	if (frame != NULL) {
		iHead = frame->iNext;
		if (iHead == NULL)
			iTail = NULL;
	}
	NKern::FMSignal(&iLock);
	return frame;
}

DIsiRouter::DIsiRouter()
	: iRequests(RouteRequests), iTelephony(HandleRequests), iAudio(HandleRequests) {
}

TInt DIsiRouter::Create() {
	TInt r = Kern::MutexCreate(iMutex, KIsiMutexName, KMutexOrdGeneral0);
	if (r != KErrNone)
		return r;
	iAudio.SetDfcQ(AudioEngine::DfcQ());
	r = iRequests.Create(KIsiThreadPriority, KIsiThreadName);
	if (r != KErrNone)
		return r;
	return iTelephony.Create(KTelephonyThreadPriority, KTelephonyThreadName);
}

void DIsiRouter::Lock() {
	NKern::ThreadEnterCS();
	Kern::MutexWait(*iMutex);
}

void DIsiRouter::Unlock() {
	Kern::MutexSignal(*iMutex);
	NKern::ThreadLeaveCS();
}

TInt DIsiRouter::Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8* aServedResources) {
	if (aObject < 0 || aObject >= KIsiMaxEndpoints)
		return KErrArgument;
	if (aServedResources && aServedResources->Length() > KIsiMaxServedResources)
		return KErrArgument;
	Lock();
	TIsiEndpointEntry& entry = iEndpoints[aObject];
	if (entry.iEndpoint && entry.iEndpoint != aEndpoint) {
		Unlock();
		return KErrAlreadyExists;
	}
	entry.iEndpoint = aEndpoint;
	entry.iObject = aObject;
	if (aServedResources && !entry.iSession) {
		if (++iLastSession == 0)
			++iLastSession;
		entry.iSession = iLastSession;
		entry.iServed = *aServedResources;
	}
	Unlock();
	return KErrNone;
}

TBool DIsiRouter::IsAttached(const TIsiFrame& aRequest) {
	Lock();
	TBool attached = iEndpoints[aRequest.iData[EIsiSenderObject]].iSession == aRequest.iSender.iSession;
	Unlock();
	return attached;
}

void DIsiRouter::Detach(MIsiEndpoint* aEndpoint) {
	Lock();
	TInt kept = 0;
	for (TInt i = 0; i < iSubscriptionCount; ++i) {
		if (iEndpoints[iSubscriptions[i].iObject].iEndpoint != aEndpoint)
			iSubscriptions[kept++] = iSubscriptions[i];
	}
	iSubscriptionCount = kept;
	for (TInt i = 0; i < KIsiMaxEndpoints; ++i) {
		if (iEndpoints[i].iEndpoint == aEndpoint) {
			TUint session = iEndpoints[i].iSession;
			if (session) {
				for (TInt resource = 0; resource < KIsiResources; ++resource) {
					if (iServers[resource].iServer)
						iServers[resource].iServer->SessionClosed(session);
				}
			}
			iEndpoints[i].iEndpoint = NULL;
			iEndpoints[i].iSession = 0;
			iEndpoints[i].iServed.Zero();
		}
	}
	Unlock();
}

TIsiEndpointEntry* DIsiRouter::FindSession(MIsiEndpoint* aEndpoint) {
	for (TInt i = 0; i < KIsiMaxEndpoints; ++i) {
		if (iEndpoints[i].iEndpoint == aEndpoint && iEndpoints[i].iSession)
			return &iEndpoints[i];
	}
	return NULL;
}

// The list is (resource, message id) pairs
TInt DIsiRouter::Subscribe(MIsiEndpoint* aEndpoint, const TDesC8& aIndications) {
	if (aIndications.Length() & 1)
		return KErrArgument;
	Lock();
	TIsiEndpointEntry* entry = FindSession(aEndpoint);
	if (!entry) {
		Unlock();
		return KErrNotReady;
	}
	TInt previousCount = iSubscriptionCount;
	for (TInt i = 0; i < aIndications.Length(); i += 2) {
		TInt index = 0;
		for (; index < iSubscriptionCount; ++index) {
			const TIsiSubscription& sub = iSubscriptions[index];
			if (sub.iObject == entry->iObject && sub.iResource == aIndications[i] && sub.iMessage == aIndications[i + 1])
				break;
		}
		if (index < iSubscriptionCount)
			continue;
		if (iSubscriptionCount == KIsiMaxSubscriptions) {
			iSubscriptionCount = previousCount;
			Unlock();
			return KErrOverflow;
		}
		TIsiSubscription& subscription = iSubscriptions[iSubscriptionCount++];
		subscription.iObject = entry->iObject;
		subscription.iResource = aIndications[i];
		subscription.iMessage = aIndications[i + 1];
		subscription.iInitialSent = EFalse;
	}
	Unlock();
	return KErrNone;
}

static TBool IsFromComputer(const TIsiFrame& aRequest) {
	return aRequest.iData[EIsiSenderObject] == KUsbPhonetLinkObject;
}

// A request leaves the channel as the APE sends it: from the Symbian device and the channel's object
TInt DIsiRouter::Send(MIsiEndpoint* aEndpoint, const TDesC8& aFrame) {
	if (aFrame.Length() < KIsiHeaderSize || aFrame.Length() > KIsiMaxFrame)
		return KErrArgument;
	TIsiFrame* frame = NewFrame();
	if (frame == NULL)
		return KErrNoMemory;
	frame->iLength = aFrame.Length();
	memcpy(frame->iData, aFrame.Ptr(), frame->iLength);
	frame->iSender.iDevice = aFrame[EIsiSenderDevice];
	frame->iSender.iObject = aFrame[EIsiSenderObject];
	frame->iData[EIsiSenderDevice] = KPnDevSos;
	SetLength(*frame);

	Lock();
	TIsiEndpointEntry* sender = FindSession(aEndpoint);
	if (!sender) {
		Unlock();
		FreeFrame(frame);
		return KErrNotReady;
	}
	frame->iSender.iSession = sender->iSession;
	frame->iSender.iProcess = Kern::CurrentProcess().iId;
	frame->iData[EIsiSenderObject] = sender->iObject;
	Unlock();
	iRequests.Add(frame);
	return KErrNone;
}

void DIsiRouter::RouteRequests(TAny* aQueue) {
	while (TIsiFrame* request = static_cast<TIsiQueue*>(aQueue)->Take())
		TheIsiRouter->Route(request);
}

void DIsiRouter::HandleRequests(TAny* aQueue) {
	while (TIsiFrame* request = static_cast<TIsiQueue*>(aQueue)->Take())
		TheIsiRouter->HandleRequest(request);
}

void DIsiRouter::HandleRequest(TIsiFrame* aRequest) {
	iServers[aRequest->iData[EIsiResource]].iServer->HandleRequest(*aRequest);
	FreeFrame(aRequest);
}

void DIsiRouter::Route(TIsiFrame* aRequest) {
	if (aRequest->iData[EIsiReceiverDevice] == KPnDevPc && !IsFromComputer(*aRequest)) {
		SendToComputer(aRequest);
		return;
	}
	TUint8 resource = aRequest->iData[EIsiResource];
	if (iServers[resource].iServer != NULL) {
		switch (iServers[resource].iThread) {
			case EIsiRouterThread:
				HandleRequest(aRequest);
				break;
			case EIsiTelephonyThread:
				iTelephony.Add(aRequest);
				break;
			case EIsiAudioThread:
				iAudio.Add(aRequest);
				break;
		}
		return;
	}
	Lock();
	TIsiEndpointEntry* server = FindServing(resource);
	if (server != NULL) {
		aRequest->iData[EIsiReceiverDevice] = KPnDevSos;
		aRequest->iData[EIsiReceiverObject] = server->iObject;
		if (IsFromComputer(*aRequest)) {
			aRequest->iData[EIsiSenderDevice] = aRequest->iSender.iDevice;
			aRequest->iData[EIsiSenderObject] = aRequest->iSender.iObject;
		}
		Deliver(*server, aRequest);
	}
	Unlock();
	if (server != NULL)
		return;
	NotIdentified(*aRequest);
	FreeFrame(aRequest);
}

void DIsiRouter::SendToComputer(TIsiFrame* aFrame) {
	Lock();
	TIsiEndpointEntry& link = iEndpoints[KUsbPhonetLinkObject];
	TBool isConnected = link.iSession != 0;
	if (isConnected)
		Deliver(link, aFrame);
	Unlock();
	if (!isConnected)
		FreeFrame(aFrame);
}

void DIsiRouter::NotIdentified(const TIsiFrame& aRequest) {
	TBuf8<6> notIdentified;
	notIdentified.SetLength(notIdentified.MaxLength());
	notIdentified.FillZ();
	notIdentified[0] = KCommServiceNotIdentifiedResp;
	notIdentified[1] = aRequest.iData[EIsiMessage];
	Reply(aRequest, KCommonMessage, notIdentified);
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

TBool DIsiRouter::Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData, TIsiCommit aCommit) {
	return SendToSender(aRequest, aRequest.iData[EIsiResource], aRequest.iData[EIsiTransaction], aMessage, aData, aCommit);
}

TBool DIsiRouter::SendToSender(const TIsiFrame& aRequest, TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData, TIsiCommit aCommit, TInt aQueueLimit) {
	TIsiFrame* frame = NewFrame();
	if (frame == NULL)
		return EFalse;
	TInt length = Min(KIsiHeaderSize + aData.Length(), KIsiMaxFrame);
	frame->iLength = length;
	frame->iData[EIsiMedia] = 0;
	TBool isFromComputer = IsFromComputer(aRequest);
	frame->iData[EIsiReceiverDevice] = isFromComputer ? aRequest.iSender.iDevice : aRequest.iData[EIsiSenderDevice];
	frame->iData[EIsiSenderDevice] = KPnDevHost;
	frame->iData[EIsiResource] = aResource;
	frame->iData[EIsiReceiverObject] = isFromComputer ? aRequest.iSender.iObject : aRequest.iData[EIsiSenderObject];
	frame->iData[EIsiSenderObject] = aRequest.iData[EIsiReceiverObject];
	frame->iData[EIsiTransaction] = aTransaction;
	frame->iData[EIsiMessage] = aMessage;
	memcpy(frame->iData + EIsiData, aData.Ptr(), length - KIsiHeaderSize);
	SetLength(*frame);
	Lock();
	TIsiEndpointEntry& entry = iEndpoints[aRequest.iData[EIsiSenderObject]];
	if (entry.iSession != aRequest.iSender.iSession || (aQueueLimit && !entry.iEndpoint->CanQueue(aQueueLimit))) {
		Unlock();
		FreeFrame(frame);
		return EFalse;
	}
	if (aCommit)
		aCommit(aRequest);
	Deliver(entry, frame);
	Unlock();
	return ETrue;
}

void DIsiRouter::Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData, TIsiDelivery aDelivery) {
	TInt length = Min(KIsiHeaderSize + aData.Length(), KIsiMaxFrame);
	Lock();
	for (TInt i = 0; i < iSubscriptionCount; ++i) {
		TIsiSubscription& subscription = iSubscriptions[i];
		if (subscription.iResource != aResource || subscription.iMessage != aMessage)
			continue;
		if (aDelivery == EIsiOncePerSubscription && subscription.iInitialSent)
			continue;
		TIsiEndpointEntry& entry = iEndpoints[subscription.iObject];
		TIsiFrame* frame = NewFrame();
		if (frame == NULL)
			continue;
		frame->iLength = length;
		memclr(frame->iData, KIsiHeaderSize);
		frame->iData[EIsiReceiverDevice] = KPnDevSos;
		frame->iData[EIsiSenderDevice] = KPnDevHost;
		frame->iData[EIsiResource] = aResource;
		frame->iData[EIsiReceiverObject] = entry.iObject;
		frame->iData[EIsiMessage] = aMessage;
		memcpy(frame->iData + EIsiData, aData.Ptr(), length - KIsiHeaderSize);
		SetLength(*frame);
		if (aDelivery != EIsiEveryEvent)
			subscription.iInitialSent = ETrue;
		Deliver(entry, frame);
	}
	Unlock();
}

TInt IsiRouter::Attach(MIsiEndpoint* aEndpoint, TInt aObject, const TDesC8* aServedResources) {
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

void IsiRouter::Register(TUint8 aResource, MIsiServer* aServer, TIsiThread aThread) {
	TheIsiRouter->iServers[aResource].iThread = aThread;
	TheIsiRouter->iServers[aResource].iServer = aServer;
}

TBool IsiRouter::Reply(const TIsiFrame& aRequest, TUint8 aMessage, const TDesC8& aData, TIsiCommit aCommit) {
	return TheIsiRouter->Reply(aRequest, aMessage, aData, aCommit);
}

TBool IsiRouter::NotifySender(const TIsiFrame& aRequest, TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData, TInt aQueueLimit) {
	return TheIsiRouter->SendToSender(aRequest, aResource, aTransaction, aMessage, aData, NULL, aQueueLimit);
}

TBool IsiRouter::IsAttached(const TIsiFrame& aRequest) {
	return TheIsiRouter->IsAttached(aRequest);
}

void IsiRouter::NotIdentified(const TIsiFrame& aRequest) {
	TheIsiRouter->NotIdentified(aRequest);
}

TDfcQue* IsiRouter::DfcQ(TIsiThread aThread) {
	switch (aThread) {
		case EIsiTelephonyThread:
			return TheIsiRouter->iTelephony.iDfcQ;
		case EIsiAudioThread:
			return TheIsiRouter->iAudio.iDfcQ;
		default:
			return TheIsiRouter->iRequests.iDfcQ;
	}
}

void IsiRouter::Indicate(TUint8 aResource, TUint8 aMessage, const TDesC8& aData, TIsiDelivery aDelivery) {
	TheIsiRouter->Indicate(aResource, aMessage, aData, aDelivery);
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
		r = TimeStart();
	if (r == KErrNone)
		r = EnergyStart();
	if (r == KErrNone)
		r = LightsStart();
	if (r == KErrNone)
		r = AudioStart();
	if (r == KErrNone)
		r = MdaifStart();
	if (r == KErrNone)
		r = AccessoryStart();
	if (r == KErrNone)
		r = SimStart();
	if (r == KErrNone)
		r = SelfTestStart();
	if (r == KErrNone)
		r = NetworkStart();
	if (r == KErrNone)
		r = CallStart();
	if (r == KErrNone)
		r = IscInstallDevices();
	Kern::Printf("ISI: startup result %d", r);
	return r;
}
