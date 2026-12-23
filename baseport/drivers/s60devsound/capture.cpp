#include <e32svr.h>
#include <u32hal.h>
#include "capture.h"
#include "../s60mdaif/mdaif_api.h"

const TInt KVideoRecordingPreference = 0x00950001;
const TInt KVideoPrerollUs = 330000;
const TInt KCaptureChannel = 61;
const TInt KCaptureSlot = 3;
__ASSERT_COMPILE(KMdaifBufferSize == 3 * KCaptureBytes);

_LIT8(KRoute, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x01\x3f\x00\x12\x00\x01\x00\x05\x00\xff\x00\x00");
_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x03\x00\x02\x00\x00\x00\x00\x00\x02\x00\x02\x00\x00");
_LIT8(KRead, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x00\x36\x00\x03\x00\x00\x00\x00\x00\x01\x00\x00");
_LIT8(KStartAmr, "\x00\x00\x6c\xe8\x0a\x00\x00\x28\x00\x1c\x00\x0a\x00\x00\x00\x00");

CCapture::CCapture(RMessage2& aBuffer, RMessage2& aError) :
	CActive(EPriorityStandard), iBuffer(aBuffer), iError(aError) {
	CActiveScheduler::Add(this);
}

CCapture::~CCapture() {
	Close();
	iChunk.Close();
}

void CCapture::Close() {
	Cancel();
	iPreroll.Close();
	iIsc.Close();
	iDriver.Close();
	iReservation.Close();
}

void CCapture::DoCancel() {
	if (iState == EReserve) {
		iReservation.Stop();
	} else if (iState == EPreroll) {
		iPreroll.Cancel();
	} else {
		iIsc.DoControl(RAudioIsc::ECancelReceive);
	}
}

void CCapture::StartL(TInt aMode, TInt aPreference) {
	static const TInt sizes[] = { 13, 14, 16, 18, 20, 21, 27, 32 };
	if (aMode >= 0 && aPreference == KVideoRecordingPreference) {
		iStartTick = User::NTickCount();
		User::LeaveIfError(iPreroll.CreateLocal());
	}
	iMode = aMode;
	iBytes = iMode >= 0 ? sizes[iMode] : KCaptureBytes;
	User::LeaveIfError(iChunk.CreateGlobal(KNullDesC, iBytes, iBytes, EOwnerThread));
	iIsc.AttachL(KCaptureChannel);
	if (iMode < 0) {
		_LIT(KFile, "AAMdaifDriver.ldd");
		_LIT(KDriver, "MdaifDriver");
		TInt result = User::LoadLogicalDevice(KFile);
		if (result != KErrAlreadyExists)
			User::LeaveIfError(result);
		User::LeaveIfError(iDriver.Open(KDriver, TVersion(1, 0, 1), KNullUnit));
		TMdaifMap map = { KMdaifBufferBase + KCaptureSlot * KMdaifBufferSize, KMdaifBufferSize, &iRing, 1 };
		User::LeaveIfError(iDriver.DoControl(EMdaifMap, &map));
	}
	iReservation.ReserveCaptureL(iStatus);
	SetActive();
}

void CCapture::ReadL() {
	if (iMode < 0) {
		TBuf8<20> read(KRead);
		read[14] = iOffset >> 8;
		iIsc.ReceiveL(iStatus, &read);
		SetActive();
	} else if (iQueued) {
		Mem::Copy(iChunk.Base(), iFrames[iHead], iBytes);
		iHead = (iHead + 1) % KQueueFrames;
		--iQueued;
		iState = EReady;
		Deliver();
		return;
	} else if (iFailure) {
		iState = EFailed;
		Deliver();
		return;
	} else if (!IsActive()) {
		iIsc.ReceiveL(iStatus);
		SetActive();
	}
	iState = ERead;
}

void CCapture::NextL() {
	if (iState != EOutstanding)
		User::Leave(KErrNotReady);
	ReadL();
}

void CCapture::PauseL() {
	if (iState == ELast || iState == EFailed)
		User::Leave(KErrNotReady);
	Close();
	iState = ELast;
}

void CCapture::RunL() {
	User::LeaveIfError(iStatus.Int());
	if (iState == EReserve && iPreroll.Handle()) {
		TInt period;
		User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL));
		TUint32 elapsed = (User::NTickCount() - iStartTick) * period;
		if (elapsed < KVideoPrerollUs) {
			iState = EPreroll;
			iPreroll.After(iStatus, KVideoPrerollUs - elapsed);
			SetActive();
			return;
		}
	}
	if (iState == EReserve || iState == EPreroll) {
		iIsc.ReceiveL(iStatus, &KRoute());
		iState = ERoute;
		SetActive();
		return;
	}
	const TDesC8& reply = iIsc.iReply;
	if (reply.Length() < 12)
		User::Leave(KErrCorrupt);
	if (reply[9] == 0xf0)
		User::Leave(KErrInUse);
	if (iState == ERoute) {
		if (reply[9] != 0x40 || reply[11])
			User::Leave(KErrNotReady);
		if (iMode >= 0) {
			TBuf8<16> start(KStartAmr);
			start[11] = 3 + iMode;
			iIsc.ReceiveL(iStatus, &start);
			iState = ERead;
		} else {
			iIsc.ReceiveL(iStatus, &KStart());
			iState = EStart;
		}
		SetActive();
		return;
	}
	if (iState == EStart) {
		if (reply.Length() != 16 || reply[9] != 0x33 || reply[13])
			User::Leave(KErrInUse);
		ReadL();
		return;
	}
	if (iMode >= 0) {
		if (reply.Length() == 12 && reply[3] == 0xe8 && reply[9] == 0x1f)
			User::Leave(KErrAbort);
		if (reply.Length() != 52 || reply[9] != 0x1d || reply[15] != 1 || reply[17] != ((iMode << 3) | 4))
			User::Leave(KErrCorrupt);
		if (iState == ERead) {
			Mem::Copy(iChunk.Base(), &reply[17], iBytes);
			iState = EReady;
		} else {
			Mem::Copy(iFrames[(iHead + iQueued) % KQueueFrames], &reply[17], iBytes);
			++iQueued;
		}
		if (iQueued < KQueueFrames) {
			iIsc.ReceiveL(iStatus);
			SetActive();
		}
	} else {
		TInt next = (iOffset + KCaptureBytes) % KMdaifBufferSize;
		if (reply.Length() != 20 || reply[9] != 0x37 || reply[11] != KCaptureSlot || reply[14] != next >> 8)
			User::Leave(KErrCorrupt);
		Mem::Copy(iChunk.Base(), reinterpret_cast<TUint8*>(iRing + iOffset), KCaptureBytes);
		iOffset = next;
		iState = EReady;
	}
	Deliver();
}

TInt CCapture::RunError(TInt aError) {
	Close();
	iFailure = aError;
	if (aError == KErrAbort && (iState == EReady || iState == EOutstanding))
		return KErrNone;
	iState = EFailed;
	if (!iError.IsNull()) {
		iError.Complete(iFailure);
		iFailure = KErrNone;
	}
	return KErrNone;
}

void CCapture::Deliver() {
	if (iState == EFailed && !iError.IsNull() && iFailure) {
		iError.Complete(iFailure);
		iFailure = KErrNone;
	}
	if (iState != EReady || iBuffer.IsNull())
		return;
	if (!iBuffer.HasCapability(ECapabilityUserEnvironment)) {
		iBuffer.Complete(KErrPermissionDenied);
		return;
	}
	TPckgBuf<TBufferEvent> event;
	event().iSize = iBytes;
	event().iLast = EFalse;
	event().iCapacity = iBytes;
	event().iNewChunk = !iShared;
	TInt error = iBuffer.Write(2, event);
	if (error) {
		iBuffer.Complete(error);
		return;
	}
	iSamples += iMode >= 0 ? 160 : KCaptureBytes / 2;
	iState = EOutstanding;
	if (iShared) {
		iBuffer.Complete(KErrNone);
	} else {
		iBuffer.Complete(iChunk);
		iShared = ETrue;
	}
}
