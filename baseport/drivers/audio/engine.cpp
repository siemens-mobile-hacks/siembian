#include <kernel/kern_priv.h>
#include "engine.h"

const TInt KThreadPriority = 27;
_LIT(KThreadName, "AudioEngine");

DAudioEngine* TheEngine;

DAudioEngine::DAudioEngine(TDfcQue* aQueue)
	: iQueue(aQueue), iPrimary(*this, aQueue, 0), iSecondary(*this, aQueue, 1), iTone(*this, aQueue), iCapture(aQueue) {
}

void DAudioEngine::AudioOpened(TInt aResult) {
	TheEngine->iPrimary.OpenCompleted(aResult);
}

TInt DAudioEngine::OpenPlayback(TPlaybackStream& aStream, TPlaybackKind aKind, TInt aRateHz) {
	if (aStream.IsOpen() || iCapture.IsOpen())
		return KErrInUse;
	if (aKind == EMixerPlayback && (iPrimary.IsOpen() || iSecondary.IsOpen()))
		return KErrInUse;
	if (aKind != EOverlayPlayback && (iPrimary.IsOpen(EMixerPlayback) || iSecondary.IsOpen(EMixerPlayback)))
		return KErrInUse;
	if (aKind == EOverlayPlayback && !iPrimary.CanAddOverlay())
		return KErrInUse;
	TBool useSecond = aKind == EOverlayPlayback || iPrimary.IsOpen() || Audio::IsMidiChannel(0);
	return (useSecond ? iSecondary : iPrimary).Open(aStream, aKind, aRateHz);
}

void DAudioEngine::SelectRoutes(TAudioOutput aOutput, TAudioInput aInput) {
	Audio::SetOutput(aOutput);
	iOutput = aOutput;
	iCapture.SelectInput(aInput);
	iTone.Interrupt();
	iSecondary.Disconnect();
	iPrimary.Disconnect();
}

EXPORT_C TDfcQue* AudioEngine::DfcQ() {
	return TheEngine->iQueue;
}

EXPORT_C TBool AudioEngine::IsActive() {
	return TheEngine->iPrimary.IsOpen() || TheEngine->iSecondary.IsOpen() || TheEngine->iCapture.IsOpen();
}

EXPORT_C TInt AudioEngine::SetEqualizer(const TInt (&aGainsQ12)[KEqualizerBands]) {
	if (TheEngine->iPrimary.IsOpen(EMixerPlayback) || TheEngine->iSecondary.IsOpen(EMixerPlayback))
		return KErrInUse;
	for (TInt i = 0; i < KEqualizerBands; ++i) {
		if (aGainsQ12[i] < KEqualizerMinQ12 || aGainsQ12[i] > KEqualizerMaxQ12)
			return KErrArgument;
	}
	TheEngine->iEffects.iEqualizer.SetGains(aGainsQ12);
	return KErrNone;
}

EXPORT_C void AudioEngine::SelectRoutes(TAudioOutput aOutput, TAudioInput aInput) {
	TheEngine->SelectRoutes(aOutput, aInput);
}

DECLARE_STANDARD_EXTENSION() {
	TDynamicDfcQue* queue;
	TInt r = Kern::DynamicDfcQCreate(queue, KThreadPriority, KThreadName);
	if (r != KErrNone)
		return r;
	TheEngine = new DAudioEngine(queue);
	if (!TheEngine)
		return KErrNoMemory;
	return Audio::Init(queue, DAudioEngine::AudioOpened);
}
