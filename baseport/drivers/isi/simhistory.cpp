#include <kernel/kern_priv.h>
#include "isi.h"
#include "simhistory.h"
#include "sha256.h"

__ASSERT_COMPILE(KSimDigestSize == KSHA256HashSize);

class DSimHistoryChannel : public DLogicalChannel {
public:
	~DSimHistoryChannel() {
		if (iClient)
			iClient->Close(NULL);
	}
	TInt DoCreate(TInt, const TDesC8*, const TVersion&);
	void HandleMsg(TMessageBase* aMessage);
	void Identify(const TDesC8& aImsi);
private:
	void Finish(TInt aResult);
	TSimHistory iHistory;
	TBool iChanged;
	DThread* iClient;
	TRequestStatus* iStatus;
	TAny* iOutput;
};

class DSimHistoryDevice : public DLogicalDevice {
public:
	TInt Install() {
		return SetName(&KSimHistoryDevice);
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Create(DLogicalChannelBase*& aChannel) {
		aChannel = new DSimHistoryChannel;
		return aChannel ? KErrNone : KErrNoMemory;
	}
};

static DSimHistoryChannel* TheChannel;
static TBool TheReady;
static TInt TheMatch = KErrNotFound;

TInt InstallSimHistory() {
	DSimHistoryDevice* device = new DSimHistoryDevice;
	if (!device)
		return KErrNoMemory;
	NKern::ThreadEnterCS();
	TInt r = Kern::InstallLogicalDevice(device);
	NKern::ThreadLeaveCS();
	return r;
}

TBool SimPreviouslyUsed() {
	return TheMatch >= 0;
}

TBool SimSubscriberUnchanged() {
	return TheMatch == KSimSaltSize;
}

void SimHistoryReady(const TDesC8& aImsi) {
	if (TheChannel && !TheReady)
		TheChannel->Identify(aImsi);
}

void DSimHistoryChannel::Identify(const TDesC8& aImsi) {
	TheReady = ETrue;
	if (!aImsi.Length()) {
		Finish(KErrNone);
		return;
	}
	if (!iHistory.Length()) {
		for (TInt i = 0; i < KSimSaltSize; i += sizeof(TUint32)) {
			TUint32 word = Kern::Random();
			iHistory.Append(reinterpret_cast<const TUint8*>(&word), sizeof(word));
		}
	}
	SHA256 hash;
	hash.Update(iHistory.Ptr(), KSimSaltSize);
	hash.Update(aImsi.Ptr(), aImsi[0] + 1);
	TPtrC8 digest(hash.Final().Ptr(), KSHA256HashSize);
	for (TInt pos = KSimSaltSize; pos < iHistory.Length(); pos += KSimDigestSize) {
		if (iHistory.Mid(pos, KSimDigestSize) == digest) {
			TheMatch = pos;
			break;
		}
	}
	if (!SimSubscriberUnchanged()) {
		TInt end = TheMatch;
		if (end == KErrNotFound) {
			end = Min(iHistory.Length(), KSimHistorySize - KSimDigestSize);
			iHistory.SetLength(end + KSimDigestSize);
		}
		TUint8* first = &iHistory[KSimSaltSize];
		memmove(first + KSimDigestSize, first, end - KSimSaltSize);
		memcpy(first, digest.Ptr(), KSimDigestSize);
		iChanged = ETrue;
	}
	Finish(KErrNone);
}

TInt DSimHistoryChannel::DoCreate(TInt, const TDesC8*, const TVersion&) {
	if (Kern::ThreadSecureId(&Kern::CurrentThread()).iId != KSimHistorySid)
		return KErrPermissionDenied;
	iClient = &Kern::CurrentThread();
	iClient->Open();
	SetDfcQ(IsiRouter::DfcQ(EIsiTelephonyThread));
	iMsgQ.Receive();
	return KErrNone;
}

void DSimHistoryChannel::Finish(TInt aResult) {
	if (!iStatus)
		return;
	if (aResult == KErrNone && iChanged)
		aResult = Kern::ThreadDesWrite(iClient, iOutput, iHistory, 0, KChunkShiftBy0, NULL);
	Kern::RequestComplete(iClient, iStatus, aResult);
}

void DSimHistoryChannel::HandleMsg(TMessageBase* aMessage) {
	TThreadMessage& msg = *static_cast<TThreadMessage*>(aMessage);
	TInt id = msg.iValue;
	if (id == TInt(ECloseMsg)) {
		Finish(KErrCancel);
		if (TheChannel == this)
			TheChannel = NULL;
		msg.Complete(KErrNone, EFalse);
		return;
	}
	TInt r = KErrNone;
	if (msg.Client() != iClient) {
		r = KErrAccessDenied;
	} else if (id == KMaxTInt) {
		Finish(KErrCancel);
	} else if (id == ELoadSimHistory) {
		if (TheChannel || TheReady) {
			r = KErrInUse;
		} else {
			r = Kern::ThreadDesRead(iClient, msg.Ptr0(), iHistory, 0, 0);
			TInt size = iHistory.Length();
			if (r == KErrNone && size && (size <= KSimSaltSize || (size - KSimSaltSize) % KSimDigestSize))
				r = KErrCorrupt;
			if (r == KErrNone) {
				TheChannel = this;
				SimCheckHistory();
			}
		}
	} else if (id == ~EWaitForSimHistory && TheChannel == this && !iStatus) {
		iStatus = static_cast<TRequestStatus*>(msg.Ptr0());
		iOutput = msg.Ptr1();
		if (TheReady)
			Finish(KErrNone);
	} else {
		r = KErrNotSupported;
	}
	if (id < 0 && r != KErrNone) {
		TRequestStatus* status = static_cast<TRequestStatus*>(msg.Ptr0());
		Kern::RequestComplete(msg.Client(), status, r);
		r = KErrNone;
	}
	msg.Complete(r, ETrue);
}
