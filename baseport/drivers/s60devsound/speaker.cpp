#include "speaker.h"
#include "playback.h"

const TInt KPrimaryChannel = 62;
const TInt KSecondaryChannel = 63;
__ASSERT_COMPILE(KBlocks * KMdaifBlockBytes == KMdaifBufferSize);

_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x00\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");

CSpeaker::CSpeaker(MRenderer& aRenderer, TBool aSecondary) :
	CActive(EPriorityStandard), iRenderer(aRenderer), iSecondary(aSecondary) {
	CActiveScheduler::Add(this);
}

CSpeaker::~CSpeaker() {
	Cancel();
	Close();
}

void CSpeaker::Close() {
	iIsc.Close();
	iDriver.Close();
	iRing = NULL;
	iDirectory = NULL;
}

TBool CSpeaker::CanAddStream() const {
	return IsActive() && !iStopping && iState == EWrite && iRate == ERate48000;
}

TBool CSpeaker::IsStopping() const {
	return IsActive() && iStopping;
}

void CSpeaker::StartL(TInt aRate) {
	if (IsActive()) {
		if (iRate != aRate)
			User::Leave(KErrInUse);
		iStopping = EFalse;
		return;
	}
	iRate = aRate;
	_LIT(KFile, "AAMdaifDriver.ldd");
	_LIT(KDriver, "MdaifDriver");
	iIsc.AttachL(iSecondary ? KSecondaryChannel : KPrimaryChannel);
	CleanupClosePushL(iIsc);
	if (!iSecondary) {
		TInt r = User::LoadLogicalDevice(KFile);
		if (r != KErrAlreadyExists)
			User::LeaveIfError(r);
	}
	User::LeaveIfError(iDriver.Open(KDriver, TVersion(1, 0, 1), KNullUnit));
	CleanupClosePushL(iDriver);
	TLinAddr ring;
	TLinAddr directory;
	TMdaifMap cursor = { KMdaifDirectory, sizeof(TMdaifDirectory), &directory, 0 };
	User::LeaveIfError(iDriver.DoControl(EMdaifMap, &cursor));
	TMdaifMap map = { KMdaifBufferBase, KMdaifBufferSize, &ring, 1 };
	User::LeaveIfError(iDriver.DoControl(iSecondary ? EMdaifMapSecondary : EMdaifMapPrimary, &map));
	iStopping = EFalse;
	if (iSecondary) {
		iState = EStart;
		ExchangeL(KStart);
	} else {
		iState = EOpen;
		ExchangeL(KOpen);
	}
	iRing = reinterpret_cast<TInt32*>(ring);
	iDirectory = reinterpret_cast<const volatile TMdaifDirectory*>(directory);
	iSubmitted = Position();
	iResetEqualizer = ETrue;
	CleanupStack::Pop(2);
}

void CSpeaker::ExchangeL(const TDesC8& aRequest) {
	TBuf8<34> packet(aRequest);
	if (iState == EVolume || iState == EAdjust) {
		packet[21] = iVolume;
		iAppliedVolume = iVolume;
	} else if (iState == EDisable) {
		packet[21] = 0;
	} else if (iState >= EStart) {
		packet[3] = KResourcePlayback;
		packet[11] = iSecondary ? KMdaifSecondarySlot : KMdaifPrimarySlot;
	}
	if (iRate == ERate44100) {
		if (iState == EStart || iState == EStop)
			packet[18] = 1;
		if (iState == EWrite)
			packet[20] = 1;
	}
	if (!iSecondary && iState == EWrite) {
		packet[23] = (iResetEqualizer ? KMdaifResetEq : 0) | (iWidening ? KMdaifWidening : 0);
		for (TInt i = 0; i < 5; ++i) {
			packet.Append(iGains[i] >> 8);
			packet.Append(iGains[i] & 255);
		}
		packet[4] = packet.Length() - 6;
	}
	iIsc.ReceiveL(iStatus, &packet);
	SetActive();
}

TUint32 CSpeaker::Position() const {
	return iDirectory ? iDirectory->iPosition : 0;
}

void CSpeaker::Stop() {
	iStopping = ETrue;
}

void CSpeaker::DoCancel() {
	iIsc.DoControl(RAudioIsc::ECancelReceive);
}

TInt CSpeaker::RunError(TInt aError) {
	Close();
	iRenderer.Failed(*this, aError);
	return KErrNone;
}

void CSpeaker::RunL() {
	User::LeaveIfError(iStatus.Int());
	if ((iState == EStart || iState == EWrite) && iIsc.iReply.Length() == 10 && iIsc.iReply[3] == KResourcePlayback) {
		if (iIsc.iReply[9] == KPlaybackPreempted)
			User::Leave(KErrInUse);
		if (iIsc.iReply[9] == KPlaybackDisconnected)
			User::Leave(KErrDisconnected);
	}
	static const TUint8 replies[] = { 0x01, 0x15, 0x15, 0x33, 0x35, 0x33, 0x15, 0x15 };
	if (iIsc.iReply.Length() < 12 || iIsc.iReply[9] != replies[iState])
		User::Leave(KErrCorrupt);
	if ((iState == EStart || iState == EStop) && (iIsc.iReply.Length() != 16 || iIsc.iReply[13]))
		User::Leave(KErrNotReady);
	if (iState == EStop && !iSecondary && iStopping) {
		iState = EDisable;
		ExchangeL(KEnable);
		return;
	}
	if (iState == EStop || iState == EDisable) {
		Close();
		if (!iStopping) {
			StartL(iRate);
		} else {
			iRenderer.Stopped();
		}
		return;
	}
	if (iStopping) {
		if (iState == EEnable) {
			iState = EDisable;
			ExchangeL(KEnable);
		} else if (iState < EStart) {
			Close();
			iRenderer.Stopped();
		} else {
			iState = EStop;
			ExchangeL(KStop);
		}
		return;
	}
	switch (iState) {
		case EOpen:
			iState = EVolume;
			ExchangeL(KVolume);
			break;
		case EVolume:
			iState = EEnable;
			ExchangeL(KEnable);
			break;
		case EEnable:
			iState = EStart;
			ExchangeL(KStart);
			break;
		case EStart:
		case EWrite:
		case EAdjust:
			if (!iSecondary && iAppliedVolume != iVolume) {
				iState = EAdjust;
				ExchangeL(KVolume);
				break;
			}
			iRenderer.RenderL(*this, iRing, iSubmitted);
			iSubmitted += KBlocks * 5;
			iState = EWrite;
			ExchangeL(KWrite);
			iResetEqualizer = EFalse;
			break;
		case EStop:
		case EDisable:
			break;
	}
}
