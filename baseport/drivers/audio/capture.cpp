#include "engine.h"

const TInt KTimeoutMs = 500;

EXPORT_C TInt TCaptureStream::OpenPcm() {
	return TheEngine->iCapture.OpenPcm(*this);
}

EXPORT_C TInt TCaptureStream::OpenAmr(TAmrMode aMode) {
	return TheEngine->iCapture.OpenAmr(*this, aMode);
}

EXPORT_C TInt TCaptureStream::Close() {
	return TheEngine->iCapture.Stop(*this);
}

EXPORT_C TBool TCaptureStream::IsOpen() const {
	return TheEngine->iCapture.IsOpen(*this);
}

DCaptureEngine::DCaptureEngine(TDfcQue* aQueue)
	: iReady(Ready, this, aQueue, 1) {
}

TInt DCaptureEngine::OpenPcm(TCaptureStream& aStream) {
	if (iStream)
		return KErrInUse;
	TInt r = Audio::OpenCapture(iRequestedInput);
	return r == KErrNone ? Begin(aStream, EFalse) : r;
}

TInt DCaptureEngine::OpenAmr(TCaptureStream& aStream, TAmrMode aMode) {
	if (iStream)
		return KErrInUse;
	TInt r = Audio::OpenAmrCapture(aMode, iRequestedInput);
	return r == KErrNone ? Begin(aStream, ETrue) : r;
}

TInt DCaptureEngine::Begin(TCaptureStream& aStream, TBool aAmr) {
	iStream = &aStream;
	iAmr = aAmr;
	iInput = iRequestedInput;
	TInt r = Arm();
	if (r != KErrNone)
		Close();
	return r;
}

TInt DCaptureEngine::Arm() {
	TInt r = iTimer.OneShot(NKern::TimerTicks(KTimeoutMs), iReady);
	if (r == KErrNone)
		Audio::NotifyCapture(&iReady);
	return r;
}

void DCaptureEngine::Disarm() {
	Audio::NotifyCapture(NULL);
	iTimer.Cancel();
	iReady.Cancel();
}

void DCaptureEngine::Ready(TAny* aSelf) {
	DCaptureEngine& self = *static_cast<DCaptureEngine*>(aSelf);
	self.Disarm();
	if (!self.Deliver() || self.Arm() != KErrNone)
		self.Abort();
}

TBool DCaptureEngine::Deliver() {
	if (iAmr) {
		TBuf8<KAmrFrameMaxBytes> frame;
		return Audio::ReadAmrFrame(frame) == KErrNone && iStream->iClient.Captured(frame);
	}
	if (Audio::ReadCapture(iSamples, KAudioCaptureSamples) != KErrNone)
		return EFalse;
	return iStream->iClient.Captured(TPtrC8(reinterpret_cast<const TUint8*>(iSamples), sizeof(iSamples)));
}

TInt DCaptureEngine::Close() {
	Disarm();
	iStream = NULL;
	return Audio::CloseCapture();
}

TInt DCaptureEngine::Stop(const TCaptureStream& aStream) {
	return IsOpen(aStream) ? Close() : KErrNone;
}

void DCaptureEngine::Abort() {
	MCaptureClient& client = iStream->iClient;
	Close();
	client.CaptureStopped();
}

void DCaptureEngine::SelectInput(TAudioInput aInput) {
	iRequestedInput = aInput;
	if (iStream && iInput != EAudioInternalMic && iInput != aInput)
		Abort();
}
