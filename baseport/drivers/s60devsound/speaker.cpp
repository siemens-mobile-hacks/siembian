#include "speaker.h"
#include "playback.h"

CSpeaker::CSpeaker(MRenderer& aRenderer, TBool aSecondary) :
	CActive(EPriorityStandard), iRenderer(aRenderer), iSecondary(aSecondary) {
	CActiveScheduler::Add(this);
}

CSpeaker::~CSpeaker() {
	Cancel();
	Close();
}

void CSpeaker::Close() {
	iStream.Close();
	iBuffer = NULL;
	iStarted = EFalse;
}

TBool CSpeaker::CanAddStream() const {
	return IsActive() && !iStopping && iStarted && iRate == ERate48000;
}

TBool CSpeaker::IsStopping() const {
	return IsActive() && iStopping;
}

static TInt SpeakerVolume(TInt aVolume) {
	return (aVolume * KSpeakerMaxVolume + KMaxVolume / 2) / KMaxVolume;
}

void CSpeaker::StartL(TInt aRate) {
	if (IsActive()) {
		if (iRate != aRate)
			User::Leave(KErrInUse);
		iStopping = EFalse;
		return;
	}
	User::LeaveIfError(iStream.Open());
	TInt r = iStream.MapBuffer(iBuffer);
	if (r != KErrNone) {
		Close();
		User::Leave(r);
	}
	iRate = aRate;
	iStopping = EFalse;
	iSubmitted = 0;
	iEffects.iResetEqualizer = ETrue;
	iAppliedVolume = iVolume;
	TPlaybackSetup setup = { iSecondary, aRate == ERate44100 ? 44100 : 48000, SpeakerVolume(iVolume) };
	iStream.StartPlayback(setup, iStatus);
	SetActive();
}

TUint32 CSpeaker::Position() const {
	return iBuffer ? iBuffer->iPlayedBlocks : 0;
}

void CSpeaker::Stop() {
	iStopping = ETrue;
}

void CSpeaker::DoCancel() {
	iStream.Stop();
}

TInt CSpeaker::RunError(TInt aError) {
	Close();
	iRenderer.Failed(*this, aError);
	return KErrNone;
}

void CSpeaker::RunL() {
	User::LeaveIfError(iStatus.Int());
	if (iStopping) {
		Close();
		iRenderer.Stopped();
		return;
	}
	if (!iSecondary && iAppliedVolume != iVolume) {
		User::LeaveIfError(iStream.SetVolume(SpeakerVolume(iVolume)));
		iAppliedVolume = iVolume;
	}
	iRenderer.RenderL(*this, iBuffer->iSamples, iSubmitted);
	iSubmitted += KBlocks;
	iStarted = ETrue;
	iStream.Write(iEffects, iStatus);
	SetActive();
	iEffects.iResetEqualizer = EFalse;
}
