#include <kernel/kernel.h>
#include <kernel/kern_priv.h>
#include "isi.h"

// The ISC channels of the S60 3rd Edition user side: IscApi.dll (class RIscApi) opens channel N as unit N of the
// logical device "IscDriver" (channels 0..31) or unit N - 32 of "IscDriverExtension" (32..63) and sends its ISI
// messages through it to the modem model's router. The router installs both devices at boot, where the N73's EStart
// loads its own drivers. Asynchronous requests are controls whose first
// argument is the client's request status. The controls are those IscApi.dll of the Nokia N73 (RM-133 v4.0839.42)
// issues; the ones nothing at boot uses, flow control, data transfer and custom functions, fail with
// KErrNotSupported.
_LIT(KIscDriverName, "IscDriver");
_LIT(KIscDriverExtensionName, "IscDriverExtension");
const TInt KIscChannels = 32;
const TInt KIscMaxServedResources = 16;
const TInt KIscMaxIndications = 512;
const TInt KIscChannelInfoSize = 2;

enum TIscControl {
	EIscInitialize = 0,
	EIscOpen = 1,
	EIscSendAsync = 3,
	EIscReceive = 4,
	EIscNotifyConnectionStatus = 7,
	EIscCloseAsync = 14,
	EIscClose = 15,
	EIscSend = 17,
	EIscChannelInfo = 21,
	EIscMaxDataSize = 22,
	EIscSubscribe = 23,
	EIscCancelReceive = 33,
	EIscCancelConnectionStatus = 35
};

class DIscDevice : public DLogicalDevice {
public:
	DIscDevice(TInt aFirstChannel, const TDesC& aName);
	virtual TInt Install();
	virtual void GetCaps(TDes8& aDes) const;
	virtual TInt Create(DLogicalChannelBase*& aChannel);
public:
	TInt iFirstChannel;
private:
	const TDesC& iDeviceName;
};

// A pending receive: the client's status, buffer and 16-bit length out
struct TIscReceive {
	TRequestStatus* iStatus;
	TAny* iBuffer;
	TAny* iNeeded;
};

class DIscChannel : public DLogicalChannelBase, public MIsiEndpoint {
public:
	DIscChannel();
	virtual ~DIscChannel();
	virtual TInt DoCreate(TInt aUnit, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Request(TInt aReqNo, TAny* a1, TAny* a2);
	virtual void Deliver(TIsiFrame* aFrame);
	virtual TBool CanQueue(TInt aLimit);
private:
	TInt Open(TAny* aArgs);
	TInt Receive(TAny* aArgs);
	TInt Send(const TAny* aMessage);
	TInt SendAsync(TAny* aArgs);
	TInt ChannelInfo(TAny* aArgs);
	TInt Subscribe(TAny* aArgs);
	void Park(TRequestStatus*& aSlot, TAny* aArgs);
	void Complete(TRequestStatus*& aSlot, TInt aReason);
	void CancelReceive();
	TBool Write(TIsiFrame* aFrame, TIscReceive& aReceive);
	void Requeue(TIsiFrame* aFrame);
	void Detach();
private:
	TInt iChannel;
	DThread* iClient;
	NFastMutex iLock;
	TIsiFrame* iQueueHead;
	TIsiFrame* iQueueTail;
	TIscReceive iReceive;
	TRequestStatus* iConnectionStatus;
	TBool iAttached;
};

DIscDevice::DIscDevice(TInt aFirstChannel, const TDesC& aName)
	: iFirstChannel(aFirstChannel), iDeviceName(aName) {
	iParseMask = KDeviceAllowUnit;
	iUnitsMask = 0xFFFFFFFF;
	iVersion = TVersion(0, 0, 0);
}

TInt DIscDevice::Install() {
	return SetName(&iDeviceName);
}

void DIscDevice::GetCaps(TDes8& /*aDes*/) const {
}

TInt DIscDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DIscChannel;
	return aChannel != NULL ? KErrNone : KErrNoMemory;
}

DIscChannel::DIscChannel() {
	iClient = &Kern::CurrentThread();
	iClient->Open();
}

DIscChannel::~DIscChannel() {
	Detach();
	iClient->Close(NULL);
}

TInt DIscChannel::DoCreate(TInt aUnit, const TDesC8* /*aInfo*/, const TVersion& /*aVer*/) {
	if (aUnit < 0 || aUnit >= KIscChannels)
		return KErrArgument;
	iChannel = static_cast<DIscDevice*>(iDevice)->iFirstChannel + aUnit;
	if (iChannel == 0)
		return KErrNone;
	TInt r = IsiRouter::Attach(this, iChannel, NULL);
	iAttached = r == KErrNone;
	return r;
}

TInt DIscChannel::Request(TInt aReqNo, TAny* a1, TAny* /*a2*/) {
	switch (aReqNo) {
		case EIscInitialize: {
			TRequestStatus* status;
			kumemget32(&status, a1, sizeof(status));
			Kern::RequestComplete(status, KErrNone);
			return KErrNone;
		}
		case EIscOpen:
			return Open(a1);
		case EIscReceive:
			return Receive(a1);
		case EIscNotifyConnectionStatus:
			Park(iConnectionStatus, a1);
			return KErrNone;
		case EIscCloseAsync: {
			TRequestStatus* status;
			kumemget32(&status, a1, sizeof(status));
			Detach();
			Kern::RequestComplete(status, KErrNone);
			return KErrNone;
		}
		case EIscClose:
			Detach();
			return KErrNone;
		case EIscSend: {
			TAny* message;
			kumemget32(&message, a1, sizeof(message));
			return Send(message);
		}
		case EIscSendAsync:
			return SendAsync(a1);
		case EIscChannelInfo:
			return ChannelInfo(a1);
		case EIscMaxDataSize:
			return KIsiMaxFrame;
		case EIscSubscribe:
			return Subscribe(a1);
		case EIscCancelReceive:
			CancelReceive();
			return KErrNone;
		case EIscCancelConnectionStatus:
			Complete(iConnectionStatus, KErrCancel);
			return KErrNone;
		default:
			Kern::Printf("IscDriver: channel %d control %d not supported", iChannel, aReqNo);
			return KErrNotSupported;
	}
}

// {status, channel, resources the channel serves (or NULL)}
TInt DIscChannel::Open(TAny* aArgs) {
	TAny* args[3];
	kumemget32(args, aArgs, sizeof(args));
	TRequestStatus* status = static_cast<TRequestStatus*>(args[0]);
	TBuf8<KIscMaxServedResources> served;
	if (args[2] != NULL)
		Kern::KUDesGet(served, *static_cast<const TDesC8*>(args[2]));
	TInt r = IsiRouter::Attach(this, iChannel, &served);
	if (r == KErrNone)
		iAttached = ETrue;
	Kern::RequestComplete(status, r);
	return KErrNone;
}

// {status, buffer, 16-bit length needed when the message does not fit}
TInt DIscChannel::Receive(TAny* aArgs) {
	TIscReceive receive;
	kumemget32(&receive, aArgs, sizeof(receive));
	NKern::FMWait(&iLock);
	if (iReceive.iStatus != NULL) {
		NKern::FMSignal(&iLock);
		return KErrInUse;
	}
	TIsiFrame* frame = iQueueHead;
	if (frame != NULL) {
		iQueueHead = frame->iNext;
		if (iQueueHead == NULL)
			iQueueTail = NULL;
	} else {
		iReceive = receive;
	}
	NKern::FMSignal(&iLock);
	if (frame != NULL && !Write(frame, receive))
		Requeue(frame);
	return KErrNone;
}

TBool DIscChannel::CanQueue(TInt aLimit) {
	NKern::FMWait(&iLock);
	for (TIsiFrame* frame = iQueueHead; frame && aLimit; frame = frame->iNext)
		--aLimit;
	NKern::FMSignal(&iLock);
	return aLimit > 0;
}

// A message reaches the pending receive, or waits in order; one that does not fit the client's buffer stays at the
// head of the queue with its length told, and the receive fails with KErrNoMemory as on the N73
void DIscChannel::Deliver(TIsiFrame* aFrame) {
	NKern::FMWait(&iLock);
	TIscReceive receive = iReceive;
	if (receive.iStatus != NULL) {
		iReceive.iStatus = NULL;
	} else {
		if (iQueueTail != NULL)
			iQueueTail->iNext = aFrame;
		else
			iQueueHead = aFrame;
		iQueueTail = aFrame;
	}
	NKern::FMSignal(&iLock);
	if (receive.iStatus != NULL && !Write(aFrame, receive))
		Requeue(aFrame);
}

void DIscChannel::Requeue(TIsiFrame* aFrame) {
	NKern::FMWait(&iLock);
	aFrame->iNext = iQueueHead;
	iQueueHead = aFrame;
	if (iQueueTail == NULL)
		iQueueTail = aFrame;
	NKern::FMSignal(&iLock);
}

TBool DIscChannel::Write(TIsiFrame* aFrame, TIscReceive& aReceive) {
	TPtrC8 message(aFrame->iData, aFrame->iLength);
	TInt maxLength = Kern::ThreadGetDesMaxLength(iClient, aReceive.iBuffer);
	if (maxLength >= aFrame->iLength) {
		TInt r = Kern::ThreadDesWrite(iClient, aReceive.iBuffer, message, 0, KChunkShiftBy0, NULL);
		IsiRouter::Free(aFrame);
		Kern::RequestComplete(iClient, aReceive.iStatus, r);
		return ETrue;
	}
	TUint16 needed = aFrame->iLength;
	TPtrC8 neededBytes(reinterpret_cast<const TUint8*>(&needed), sizeof(needed));
	Kern::ThreadDesWrite(iClient, aReceive.iNeeded, neededBytes, 0, KChunkShiftBy0, NULL);
	Kern::RequestComplete(iClient, aReceive.iStatus, KErrNoMemory);
	return EFalse;
}

void DIscChannel::CancelReceive() {
	NKern::FMWait(&iLock);
	TRequestStatus* status = iReceive.iStatus;
	iReceive.iStatus = NULL;
	NKern::FMSignal(&iLock);
	if (status != NULL)
		Kern::RequestComplete(iClient, status, KErrCancel);
}

// {status, message}
TInt DIscChannel::SendAsync(TAny* aArgs) {
	TAny* args[2];
	kumemget32(args, aArgs, sizeof(args));
	TRequestStatus* status = static_cast<TRequestStatus*>(args[0]);
	Kern::RequestComplete(status, Send(args[1]));
	return KErrNone;
}

TInt DIscChannel::Send(const TAny* aMessage) {
	NKern::ThreadEnterCS();
	HBuf8* frame = HBuf8::New(KIsiMaxFrame);
	NKern::ThreadLeaveCS();
	if (frame == NULL)
		return KErrNoMemory;
	Kern::KUDesGet(*frame, *static_cast<const TDesC8*>(aMessage));
	TInt r = IsiRouter::Send(this, *frame);
	frame->FillZ();
	NKern::ThreadEnterCS();
	delete frame;
	NKern::ThreadLeaveCS();
	return r;
}

// {channel, two bytes out}: the channel's 16-bit object id, big-endian
TInt DIscChannel::ChannelInfo(TAny* aArgs) {
	TAny* args[2];
	kumemget32(args, aArgs, sizeof(args));
	TInt channel = reinterpret_cast<TInt>(args[0]);
	TBuf8<KIscChannelInfoSize> info;
	info.Append(channel >> 8);
	info.Append(channel & 0xFF);
	Kern::KUDesPut(*static_cast<TDes8*>(args[1]), info);
	return KErrNone;
}

// {(resource, message id) pairs of the indications wanted}
TInt DIscChannel::Subscribe(TAny* aArgs) {
	TAny* list;
	kumemget32(&list, aArgs, sizeof(list));
	NKern::ThreadEnterCS();
	HBuf8* indications = HBuf8::New(KIscMaxIndications);
	NKern::ThreadLeaveCS();
	if (indications == NULL)
		return KErrNoMemory;
	Kern::KUDesGet(*indications, *static_cast<const TDesC8*>(list));
	TInt r = IsiRouter::Subscribe(this, *indications);
	NKern::ThreadEnterCS();
	delete indications;
	NKern::ThreadLeaveCS();
	return r;
}

void DIscChannel::Park(TRequestStatus*& aSlot, TAny* aArgs) {
	TRequestStatus* status;
	kumemget32(&status, aArgs, sizeof(status));
	Complete(aSlot, KErrCancel);
	aSlot = status;
}

void DIscChannel::Complete(TRequestStatus*& aSlot, TInt aReason) {
	if (aSlot != NULL)
		Kern::RequestComplete(iClient, aSlot, aReason);
}

void DIscChannel::Detach() {
	if (iAttached)
		IsiRouter::Detach(this);
	iAttached = EFalse;

	NKern::FMWait(&iLock);
	TIsiFrame* frame = iQueueHead;
	iQueueHead = NULL;
	iQueueTail = NULL;
	NKern::FMSignal(&iLock);
	while (frame != NULL) {
		TIsiFrame* next = frame->iNext;
		IsiRouter::Free(frame);
		frame = next;
	}
	CancelReceive();
	Complete(iConnectionStatus, KErrCancel);
}

static TInt InstallDevice(TInt aFirstChannel, const TDesC& aName) {
	DIscDevice* device = new DIscDevice(aFirstChannel, aName);
	if (device == NULL)
		return KErrNoMemory;
	return Kern::InstallLogicalDevice(device);
}

TInt IscInstallDevices() {
	NKern::ThreadEnterCS();
	TInt r = InstallDevice(0, KIscDriverName);
	if (r == KErrNone)
		r = InstallDevice(KIscChannels, KIscDriverExtensionName);
	NKern::ThreadLeaveCS();
	return r;
}
