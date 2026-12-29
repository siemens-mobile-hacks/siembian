#include <e32svr.h>
#include <u32hal.h>
#include "capture.h"

CCapture::CCapture(RMessage2& aBuffer, RMessage2& aError) :
	CActive(EPriorityStandard), iBuffer(aBuffer), iError(aError), iData(NULL, 0) {
	CActiveScheduler::Add(this);
}

CCapture::~CCapture() {
	Close();
	iChunk.Close();
}

void CCapture::Close() {
	Cancel();
	iTimer.Close();
	iStream.Close();
	iReservation.Close();
}

void CCapture::DoCancel() {
	if (iState == EReserve) {
		iReservation.Stop();
	} else if (iState == EDelay) {
		iTimer.Cancel();
	} else {
		iStream.Stop();
	}
}

void CCapture::StartL(TInt aMode, TInt aDelayUs) {
	static const TInt sizes[] = { 13, 14, 16, 18, 20, 21, 27, 32 };
	iStartTick = User::NTickCount();
	iDelayUs = aDelayUs;
	User::LeaveIfError(iTimer.CreateLocal());
	iMode = aMode;
	iBytes = iMode >= 0 ? sizes[iMode] : KCaptureBytes;
	User::LeaveIfError(iChunk.CreateGlobal(KNullDesC, iBytes, iBytes, EOwnerThread));
	iData.Set(iChunk.Base(), 0, iBytes);
	User::LeaveIfError(iStream.Open());
	iReservation.ReserveCaptureL(iStatus);
	SetActive();
}

void CCapture::Read() {
	iState = ERead;
	iStream.ReadCapture(iData, iStatus);
	SetActive();
}

void CCapture::NextL() {
	if (iState != EOutstanding)
		User::Leave(KErrNotReady);
	Read();
}

void CCapture::PauseL() {
	if (iState == ELast || iState == EFailed)
		User::Leave(KErrNotReady);
	Close();
	iState = ELast;
}

void CCapture::RunL() {
	User::LeaveIfError(iStatus.Int());
	if (iState == EReserve && iDelayUs) {
		TInt period;
		User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL));
		TUint32 elapsed = (User::NTickCount() - iStartTick) * period;
		if (elapsed < TUint32(iDelayUs)) {
			iState = EDelay;
			iTimer.After(iStatus, iDelayUs - elapsed);
			SetActive();
			return;
		}
	}
	if (iState != ERead) {
		User::LeaveIfError(iStream.StartCapture(iMode));
		Read();
		return;
	}
	if (iData.Length() != iBytes)
		User::Leave(KErrCorrupt);
	iState = EReady;
	Deliver();
}

TInt CCapture::RunError(TInt aError) {
	Close();
	iFailure = aError;
	iState = EFailed;
	Deliver();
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
