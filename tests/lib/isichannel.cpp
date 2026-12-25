#include "isichannel.h"

_LIT(KIscDevice, "IscDriver");
_LIT(KIscExtensionDevice, "IscDriverExtension");
const TInt KIscChannelsPerDevice = 32;
const TInt KMaxFrameSize = 512;
const TInt KAnswerTimeoutUs = 2000000;

enum TIscControl {
	EIscOpen = 1,
	EIscReceive = 4,
	EIscSend = 17,
	EIscSubscribe = 23,
	EIscCancelReceive = 33
};

TInt RIsiChannel::Open(TInt aChannel, const TDesC8& aServedResources) {
	TBool isExtension = aChannel >= KIscChannelsPerDevice;
	TInt r = DoCreate(isExtension ? KIscExtensionDevice() : KIscDevice(), TVersion(0, 0, 0),
		aChannel % KIscChannelsPerDevice, NULL, NULL, EOwnerThread);
	if (r != KErrNone)
		return r;
	TRequestStatus status = KRequestPending;
	const TAny* args[] = { &status, reinterpret_cast<TAny*>(aChannel), &aServedResources };
	r = DoControl(EIscOpen, args);
	if (r == KErrNone) {
		User::WaitForRequest(status);
		r = status.Int();
	}
	if (r != KErrNone)
		Close();
	return r;
}

TInt RIsiChannel::Send(TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData) {
	TBuf8<KMaxFrameSize> frame;
	frame.FillZ(EIsiData);
	frame[EIsiResource] = aResource;
	frame[EIsiTransaction] = aTransaction;
	frame[EIsiMessage] = aMessage;
	frame.Append(aData);
	const TAny* args[] = { &frame };
	return DoControl(EIscSend, args);
}

TInt RIsiChannel::Receive(TRequestStatus& aStatus, TDes8& aFrame) {
	aFrame.Zero();
	aStatus = KRequestPending;
	TAny* args[] = { &aStatus, &aFrame, &iNeeded };
	return DoControl(EIscReceive, args);
}

void RIsiChannel::CancelReceive() {
	DoControl(EIscCancelReceive);
}

TInt RIsiChannel::Subscribe(const TDesC8& aIndications) {
	const TAny* args[] = { &aIndications };
	return DoControl(EIscSubscribe, args);
}

TInt RIsiChannel::NeededLength() const {
	return iNeeded();
}

TInt RIsiChannel::ReceiveWithin(TDes8& aFrame, TInt aTimeoutUs) {
	RTimer timer;
	TInt r = timer.CreateLocal();
	if (r != KErrNone)
		return r;
	TRequestStatus status;
	r = Receive(status, aFrame);
	if (r == KErrNone) {
		TRequestStatus expired;
		timer.After(expired, aTimeoutUs);
		User::WaitForRequest(status, expired);
		TBool isExpired = status == KRequestPending;
		if (isExpired) {
			CancelReceive();
			User::WaitForRequest(status);
		} else {
			timer.Cancel();
			User::WaitForRequest(expired);
		}
		r = isExpired && status == KErrCancel ? KErrTimedOut : status.Int();
	}
	timer.Close();
	return r;
}

TInt RIsiChannel::Ask(TUint8 aResource, TUint8 aTransaction, TUint8 aMessage, const TDesC8& aData, TDes8& aReply) {
	TInt r = Send(aResource, aTransaction, aMessage, aData);
	return r == KErrNone ? ReceiveWithin(aReply, KAnswerTimeoutUs) : r;
}

TPtrC8 RIsiChannel::Tail(const TDesC8& aFrame, TInt aOffset) {
	return aFrame.Mid(Min(aOffset, aFrame.Length()));
}
