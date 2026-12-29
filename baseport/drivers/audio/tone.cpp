#include "engine.h"

// The oscillators of the DSP cover this range. The engine computes other frequencies itself.
const TInt KDspMinHz = 51;
const TInt KDspMaxHz = 4000;
const TInt KSoftwareGainQ15 = 8192;
const TInt KDspDrainMs = 60;
const TInt KPcmDrainBlocks = 13;
const TInt KNoLoop = -1;

EXPORT_C TInt TToneStream::Play(const TToneNote* aNotes, TInt aCount, TInt aVolume) {
	return TheEngine->iTone.Play(*this, aNotes, aCount, aVolume);
}

EXPORT_C TInt TToneStream::SetVolume(TInt aVolume) {
	return TheEngine->iTone.SetVolume(*this, aVolume);
}

EXPORT_C TInt TToneStream::Stop() {
	return TheEngine->iTone.Stop(*this);
}

EXPORT_C TBool TToneStream::IsPlaying() const {
	return TheEngine->iTone.IsPlaying(*this);
}

DToneEngine::DToneEngine(DAudioEngine& aEngine, TDfcQue* aQueue)
	: iEngine(aEngine), iDfc(Advance, this, aQueue, 1) {
}

static TInt Sine(TInt& aPhase, TInt aFrequency, TInt aRateHz) {
	static const TInt16 KQuarter[] = {
		0, 101, 201, 301, 401, 501, 601, 700, 799, 897, 995, 1092,
		1189, 1285, 1380, 1474, 1567, 1660, 1751, 1842, 1931, 2019, 2106, 2191,
		2276, 2359, 2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035, 3102,
		3166, 3229, 3290, 3349, 3406, 3461, 3513, 3564, 3612, 3659, 3703, 3745,
		3784, 3822, 3857, 3889, 3920, 3948, 3973, 3996, 4017, 4036, 4052, 4065,
		4076, 4085, 4091, 4095, 4096
	};
	TInt index = aRateHz == 44100 ? aPhase * 256 / 44100 : aPhase * 256 / 48000;
	aPhase += aFrequency;
	if (aPhase >= aRateHz)
		aPhase -= aRateHz;
	TInt offset = index & 63;
	TInt sample = KQuarter[(index & 64) ? 64 - offset : offset];
	return (index & 128) ? -sample : sample;
}

static TBool IsDspFrequency(TInt aHz) {
	return !aHz || (aHz >= KDspMinHz && aHz < KDspMaxHz);
}

TInt DToneEngine::SetNotes(const TToneNote* aNotes, TInt aCount, TInt aRateHz) {
	if (aCount <= 0)
		return KErrArgument;
	TBool software = EFalse;
	TInt loopEnd = 0;
	for (TInt i = 0; i < aCount; ++i) {
		const TToneNote& note = aNotes[i];
		if (note.iFirstHz >= aRateHz / 2 || note.iSecondHz >= aRateHz / 2)
			return KErrArgument;
		if (note.iDurationMs != KToneEndless && (note.iDurationMs <= 0 || note.iDurationMs > KToneMaxMs))
			return KErrArgument;
		if (note.iLoopNotes > i + 1 - loopEnd)
			return KErrArgument;
		if (note.iLoopNotes)
			loopEnd = i + 1;
		if (!IsDspFrequency(note.iFirstHz) || !IsDspFrequency(note.iSecondHz))
			software = ETrue;
	}
	iNotes = aNotes;
	iCount = aCount;
	iIndex = 0;
	iReturns = KNoLoop;
	iSoftware = software;
	iRateHz = aRateHz;
	iRemaining = 0;
	iTail = 0;
	return KErrNone;
}

void DToneEngine::SetGain(TInt aVolume) {
	iGainQ15 = aVolume * (iSoftware ? KSoftwareGainQ15 : KAudioUnityGainQ15) / KToneMaxVolume;
}

TInt DToneEngine::Play(TToneStream& aStream, const TToneNote* aNotes, TInt aCount, TInt aVolume) {
	if (iStream)
		return KErrInUse;
	if (aVolume < 0 || aVolume > KToneMaxVolume)
		return KErrArgument;
	TBool useSecond = !iEngine.iPrimary.IsOpen() && iEngine.iSecondary.IsOpen();
	DPlaybackChannel& channel = useSecond ? iEngine.iSecondary : iEngine.iPrimary;
	if (channel.iOpening == DPlaybackChannel::EWaitingForOpen || channel.IsOpen(EVoicePlayback))
		return KErrInUse;
	TInt r = SetNotes(aNotes, aCount, channel.iRateHz == 44100 ? 44100 : 48000);
	if (r != KErrNone)
		return r;
	SetGain(aVolume);
	iStream = &aStream;
	iChannel = &channel;
	iDraining = EFalse;
	if (channel.iOpening == DPlaybackChannel::EPriming) {
		iStarting = ETrue;
		return KRequestPending;
	}
	if (!channel.IsOpen()) {
		r = iEngine.UpdateVolume();
		if (r == KErrNone)
			r = iSoftware ? Audio::OpenPlayback() : Audio::OpenTone();
		if (r == KRequestPending) {
			channel.iOpening = DPlaybackChannel::EWaitingForOpen;
			iStarting = ETrue;
			return KRequestPending;
		}
		if (r != KErrNone) {
			End(EFalse);
			return r;
		}
	}
	return Begin();
}

TInt DToneEngine::Begin() {
	if (iSoftware) {
		iChannel->CancelRefill();
		iChannel->iSubmitted = NKern::TickCount();
		iChannel->iDfc.Enque();
		return KErrNone;
	}
	TInt r = StartNote();
	if (r != KErrNone) {
		Silence();
		End(EFalse);
	}
	return r;
}

void DToneEngine::OpenCompleted(TInt aResult) {
	MToneClient& client = iStream->iClient;
	iStarting = EFalse;
	if (aResult == KErrNone) {
		aResult = Begin();
	} else {
		End(EFalse);
	}
	client.ToneStarted(aResult);
}

void DToneEngine::End(TBool aNotify) {
	iTimer.Cancel();
	iDfc.Cancel();
	MToneClient& client = iStream->iClient;
	TBool starting = iStarting;
	iStream = NULL;
	iChannel = NULL;
	iStarting = EFalse;
	iEngine.UpdateVolume();
	if (!aNotify)
		return;
	if (starting) {
		client.ToneStarted(KErrCancel);
	} else {
		client.ToneEnded();
	}
}

// Ends the sound of the tone. The tone itself ends with End.
TInt DToneEngine::Silence() {
	DPlaybackChannel& channel = *iChannel;
	TInt r = KErrNone;
	if (!channel.iOpening && !iSoftware && !iDraining)
		r = Audio::SetTone(0, 0, 0);
	if (channel.IsOpen())
		return r;
	channel.iOpening = DPlaybackChannel::EReady;
	channel.CancelRefill();
	TInt close = Audio::ClosePlayback(channel.iIndex);
	return r == KErrNone ? close : r;
}

TInt DToneEngine::Stop(const TToneStream& aStream) {
	if (!IsPlaying(aStream))
		return KErrNone;
	TInt r = Silence();
	End(EFalse);
	return r;
}

TInt DToneEngine::Interrupt() {
	if (!iStream)
		return KErrNone;
	TInt r = Silence();
	End(ETrue);
	return r;
}

TInt DToneEngine::SetVolume(const TToneStream& aStream, TInt aVolume) {
	if (!IsPlaying(aStream) || iDraining)
		return KErrNotReady;
	if (aVolume < 0 || aVolume > KToneMaxVolume)
		return KErrArgument;
	SetGain(aVolume);
	if (iSoftware || iChannel->iOpening)
		return KErrNone;
	TInt r = Apply();
	if (r != KErrNone)
		Interrupt();
	return r;
}

TInt DToneEngine::Apply() const {
	return Audio::SetTone(iFrequency[0], iFrequency[1], 0, iGainQ15);
}

TBool DToneEngine::NextNote() {
	if (iIndex && iNotes[iIndex - 1].iLoopNotes) {
		const TToneNote& last = iNotes[iIndex - 1];
		if (iReturns == KNoLoop)
			iReturns = last.iLoopCount;
		if (iReturns) {
			iIndex -= last.iLoopNotes;
			if (last.iLoopCount != KToneLoopEndless)
				--iReturns;
		} else {
			iReturns = KNoLoop;
		}
	}
	if (iIndex == iCount) {
		iReturns = 0;
		return EFalse;
	}
	const TToneNote& note = iNotes[iIndex++];
	iPhase[0] = 0;
	iPhase[1] = 0;
	iFrequency[0] = note.iFirstHz;
	iFrequency[1] = note.iSecondHz;
	iRemaining = note.iDurationMs;
	return ETrue;
}

TInt DToneEngine::StartNote() {
	if (!NextNote())
		return KErrEof;
	TInt r = iChannel->iOpening ? KErrNone : Apply();
	if (r == KErrNone && iRemaining > 0)
		r = iTimer.OneShot(NKern::TimerTicks(iRemaining), iDfc);
	return r;
}

void DToneEngine::Advance(TAny* aSelf) {
	DToneEngine& self = *static_cast<DToneEngine*>(aSelf);
	if (!self.iDraining) {
		TInt r = self.StartNote();
		if (r == KErrNone)
			return;
		if (r == KErrEof && !self.iChannel->IsOpen() && Audio::SetTone(0, 0, 0) == KErrNone) {
			self.iDraining = ETrue;
			if (self.iTimer.OneShot(NKern::TimerTicks(KDspDrainMs), self.iDfc) == KErrNone)
				return;
		}
	}
	self.Interrupt();
}

// Returns EFalse when the last note has left the buffers
TBool DToneEngine::Mix(TUint16* aBuffer, TInt aWords) {
	for (TInt i = 0; i < aWords; i += 2) {
		if (!iRemaining && NextNote() && iRemaining > 0)
			iRemaining = (iRemaining * (iRateHz / 100) + 5) / 10;
		if (!iRemaining)
			return ++iTail < KPcmDrainBlocks;
		TInt sample = Sine(iPhase[0], iFrequency[0], iRateHz) + Sine(iPhase[1], iFrequency[1], iRateHz);
		sample = (sample * iGainQ15) >> 15;
		for (TInt channel = 0; channel < 2; ++channel) {
			TInt value = TInt16(aBuffer[i + channel]) + sample;
			aBuffer[i + channel] = Max(-32768, Min(32767, value));
		}
		if (iRemaining > 0)
			--iRemaining;
	}
	return ETrue;
}
