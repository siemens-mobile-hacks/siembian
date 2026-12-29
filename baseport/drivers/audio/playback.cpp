#include "engine.h"

const TInt KTimeoutMs = 100;
const TInt KPrimeMs = 24;
const TInt KVoiceDrainBlocks = 3;

EXPORT_C TInt TPlaybackStream::Open(TPlaybackKind aKind, TInt aRateHz) {
	return TheEngine->OpenPlayback(*this, aKind, aRateHz);
}

EXPORT_C TInt TPlaybackStream::Write(const TPcmWrite& aWrite) {
	return iChannel ? iChannel->Write(aWrite) : KErrNotReady;
}

EXPORT_C TInt TPlaybackStream::Close() {
	return iChannel ? iChannel->Stop() : KErrNone;
}

EXPORT_C void TPlaybackStream::SetMuted(TBool aMuted) {
	if (iChannel)
		iChannel->SetMuted(aMuted);
}

EXPORT_C TInt TPlaybackStream::SetVolume(TInt aVolume) {
	if (aVolume < 0 || aVolume > KSpeakerMaxVolume)
		return KErrArgument;
	TInt previous = iVolume;
	iVolume = aVolume;
	if (!iChannel)
		return KErrNone;
	TInt r = TheEngine->UpdateVolume();
	if (r != KErrNone)
		iVolume = previous;
	return r;
}

DPlaybackChannel::DPlaybackChannel(DAudioEngine& aEngine, TDfcQue* aQueue, TUint aIndex)
	: iEngine(aEngine), iIndex(aIndex), iDfc(Refill, this, aQueue, 1) {
}

TBool DPlaybackChannel::HasTone() const {
	return iEngine.iTone.iChannel == this;
}

TBool DPlaybackChannel::MixesTone() const {
	return iOpening != EPriming && HasTone() && iEngine.iTone.UsesPcm();
}

TBool DPlaybackChannel::HasEffects() const {
	return iStream && (iKind == EMediaPlayback || iKind == EMixerPlayback);
}

TBool DPlaybackChannel::CanAddOverlay() const {
	if (!IsOpen(EMixerPlayback) || iOpening || iEngine.iTone.iChannel)
		return EFalse;
	return !iEngine.iEffects.iEqualizer.IsEnabled();
}

TInt DPlaybackChannel::CheckKind(TPlaybackKind aKind, TInt aRateHz) const {
	if (aKind == EVoicePlayback)
		return aRateHz == KVoiceRateHz ? KErrNone : KErrArgument;
	if (aRateHz != 44100 && aRateHz != 48000)
		return KErrArgument;
	if (aKind == EOverlayPlayback && (aRateHz != 48000 || iEngine.iPrimary.iRateHz != 48000))
		return KErrNotSupported;
	return aRateHz == 44100 && (iIndex || MixesTone()) ? KErrInUse : KErrNone;
}

TInt DPlaybackChannel::Open(TPlaybackStream& aStream, TPlaybackKind aKind, TInt aRateHz) {
	if (iOpening || iStream)
		return KErrInUse;
	TInt r = CheckKind(aKind, aRateHz);
	if (r != KErrNone)
		return r;
	iStream = &aStream;
	iKind = aKind;
	aStream.iChannel = this;
	r = iEngine.UpdateVolume();
	if (r != KErrNone) {
		Detach();
		return r;
	}
	TBool voice = aKind == EVoicePlayback;
	if (HasTone() && (voice || !MixesTone())) {
		r = Audio::ClosePlayback(iIndex);
		if (voice || iEngine.iTone.IsDraining() || r != KErrNone) {
			CancelRefill();
			iEngine.iTone.End(ETrue);
		}
	}

	if (r == KErrNone && !MixesTone()) {
		if (aKind == EOverlayPlayback) {
			r = Audio::OpenStereoOverlay();
		} else {
			r = voice ? Audio::OpenReceiver() : Audio::OpenPlayback(iIndex, aRateHz);
		}
	}
	iRateHz = aRateHz;
	if (r == KRequestPending) {
		iOpening = EWaitingForOpen;
		if (!HasEffects() || HasTone())
			return KRequestPending;
		// The client may wait until its leading silence has played, so the engine takes it before the speaker opens
		iOpening = EPriming;
		r = KErrNone;
	}
	FinishOpen(r);
	return r;
}

void DPlaybackChannel::FinishOpen(TInt aResult) {
	if (HasTone() && !MixesTone() && (aResult != KErrNone || iEngine.iTone.Apply() != KErrNone))
		iEngine.iTone.End(ETrue);
	if (aResult != KErrNone) {
		Detach();
		iEngine.UpdateVolume();
		return;
	}
	iWaitingForGain = EFalse;
	iPrimingSpeaker = !iIndex && HasEffects() && !HasTone();
	iStarted = NKern::TickCount();
	iSubmitted = iStarted;
	iSilenceBlocks = 0;
	iConsecutiveSilence = 0;
	iWrites = 0;
}

void DPlaybackChannel::OpenCompleted(TInt aResult) {
	TBool priming = iOpening == EPriming;
	iOpening = EReady;
	if (!iStream) {
		iEngine.iTone.OpenCompleted(aResult);
		return;
	}
	if (priming) {
		if (HasTone())
			iEngine.iTone.OpenCompleted(aResult);
		if (aResult != KErrNone)
			Fail(aResult);
		return;
	}
	MPlaybackClient& client = iStream->iClient;
	FinishOpen(aResult);
	client.PlaybackOpened(aResult);
}

void DPlaybackChannel::Detach() {
	iStream->iChannel = NULL;
	iStream = NULL;
	iRateHz = 0;
	iMuted = EFalse;
}

TInt DPlaybackChannel::Stop() {
	CancelRefill();
	TInt r = KErrNone;
	if (HasTone()) {
		DPlaybackChannel& other = iIndex ? iEngine.iPrimary : iEngine.iSecondary;
		if (other.iStream && !MixesTone()) {
			iEngine.iTone.iChannel = &other;
		} else {
			r = iEngine.iTone.Silence();
			iEngine.iTone.End(ETrue);
		}
	}
	iOpening = EReady;
	iPending = EFalse;
	iWords = 0;
	iAdvancedWords = 0;
	iOffset = 0;
	if (HasEffects())
		iEngine.iEffects.Reset();
	Detach();
	TInt close = Audio::ClosePlayback(iIndex);
	iEngine.UpdateVolume();
	Kern::Printf("Playback %d: %d writes, %u ticks, %d silence blocks, close %d", iIndex, iWrites,
		NKern::TickCount() - iStarted, iSilenceBlocks, close);
	return r == KErrNone ? close : r;
}

void DPlaybackChannel::Fail(TInt aReason) {
	MPlaybackClient& client = iStream->iClient;
	TBool opening = iOpening == EWaitingForOpen;
	Stop();
	if (opening) {
		client.PlaybackOpened(aReason);
	} else {
		client.PlaybackStopped(aReason);
	}
}

// The earpiece does not depend on the output
void DPlaybackChannel::Disconnect() {
	if (iStream && iKind != EVoicePlayback)
		Fail(KErrDisconnected);
}

void DPlaybackChannel::SetMuted(TBool aMuted) {
	iMuted = aMuted;
}

static TInt16 PlanarToPcm16(TInt32 aSample) {
	return Max(-32768, Min(32767, aSample >> 8));
}

TInt DPlaybackChannel::Write(const TPcmWrite& aWrite) {
	if (iOpening == EWaitingForOpen || iPending)
		return KErrInUse;
	if (aWrite.iBlockCount <= 0 || aWrite.iBlockCount > KPcmWriteBlocks)
		return KErrArgument;
	if (iKind == EMixerPlayback &&
		(aWrite.iBlockCount != KPcmWriteBlocks || !TSpeakerEffects::AreGainsValid(aWrite.iEffects.iGainsQ12))) {
		return KErrArgument;
	}
	TBool priming = iWords && NeedsPriming();
	if (iKind == EVoicePlayback) {
		iVoice = aWrite;
	} else {
		TInt tail = (iOffset + iWords) % KRingWords;
		iEffects[tail / KPrimeWords] = aWrite.iEffects;
		const TInt32* ring = static_cast<const TInt32*>(aWrite.iRing);
		for (TInt i = 0; i < aWrite.iBlockCount; ++i) {
			const TInt32* block = ring + (aWrite.iFirstBlock + i) % aWrite.iRingBlocks * KPcmBlockWords;
			for (TInt frame = 0; frame < KPcmBlockFrames; ++frame) {
				iSamples[tail++] = PlanarToPcm16(block[frame]);
				iSamples[tail++] = PlanarToPcm16(block[frame + KPcmBlockFrames]);
			}
			if (tail == KRingWords)
				tail = 0;
		}
		iWords += aWrite.iBlockCount * KPcmBlockWords;
	}
	++iWrites;
	iPending = ETrue;
	CancelRefill();
	if (!priming)
		iSubmitted = NKern::TickCount();
	TInt r = Pump();
	if (r != KErrNone)
		Stop();
	return r;
}

void DPlaybackChannel::CancelRefill() {
	Audio::NotifyPlayback(iIndex, NULL);
	iTimer.Cancel();
	iDfc.Cancel();
}

TInt DPlaybackChannel::WaitForBuffer() {
	TUint32 elapsed = NKern::TickCount() - iSubmitted;
	TUint32 timeout = NKern::TimerTicks(KTimeoutMs);
	if (elapsed >= timeout)
		return KErrTimedOut;
	TInt r = iTimer.OneShot(timeout - elapsed, iDfc);
	if (r == KErrNone)
		Audio::NotifyPlayback(iIndex, &iDfc);
	return r;
}

void DPlaybackChannel::CompleteWrite() {
	iPending = EFalse;
	iStream->iClient.PlaybackWritten();
}

TInt DPlaybackChannel::PumpVoice() {
	if (!Audio::PlaybackReady(iIndex))
		return WaitForBuffer();
	if (!iPending) {
		TInt r = Audio::WritePlayback(iIndex, NULL, 0);
		if (r != KErrNone)
			return r;
		++iSilenceBlocks;
		if (++iConsecutiveSilence == KVoiceDrainBlocks)
			return KErrNone;
		iSubmitted = NKern::TickCount();
		return WaitForBuffer();
	}

	const TUint16* block = static_cast<const TUint16*>(iVoice.iRing) + iVoice.iFirstBlock * KAudioReceiverWords;
	TInt r = Audio::WritePlayback(iIndex, block, iMuted ? 0 : KAudioReceiverWords);
	if (r != KErrNone)
		return r;
	iConsecutiveSilence = 0;
	iVoice.iFirstBlock = (iVoice.iFirstBlock + 1) % iVoice.iRingBlocks;
	--iVoice.iBlockCount;
	iSubmitted = NKern::TickCount();
	r = WaitForBuffer();
	if (r == KErrNone && !iVoice.iBlockCount)
		CompleteWrite();
	return r;
}

TInt DPlaybackChannel::ApplyEffects(TUint16* aBuffer, TInt aWords) {
	TBool mixer = iKind == EMixerPlayback;
	if (mixer && iOpening == EPriming)
		return KErrNone;
	TEqualizerBank bank = mixer ? EEqualizer100Hz : EEqualizer60Hz;
	TSpeakerEffects& effects = iEngine.iEffects;
	if (mixer && aWords) {
		const TPcmEffects& block = iEffects[iOffset / KPrimeWords];
		if (!iIndex && iOpening == EReady && iEngine.iOutput == EAudioStereoHeadset) {
			TInt r = Audio::SetStereoWidening(block.iWidening);
			if (r != KErrNone)
				return r;
		}
		if (block.iResetEqualizer && !(iOffset % KPrimeWords)) {
			TInt r = effects.RestartEqualizer(bank);
			if (r != KErrNone)
				return r;
		}
		effects.iEqualizer.SetGains(block.iGainsQ12);
	}
	return effects.Filter(aBuffer, aWords, iRateHz == 44100, bank, !iIndex && !MixesTone());
}

TBool DPlaybackChannel::NeedsPriming() const {
	if (iConsecutiveSilence)
		return ETrue;
	return !iIndex && iStream && !iOffset && iWrites <= 1 && iEngine.iEffects.iEqualizer.IsEnabled();
}

void DPlaybackChannel::ReportPosition() {
	TInt blocks = iAdvancedWords / KPcmBlockWords;
	iAdvancedWords %= KPcmBlockWords;
	if (blocks)
		iStream->iClient.PlaybackAdvanced(blocks);
}

TInt DPlaybackChannel::Prime(TUint32 aTicks) {
	TInt r = iTimer.OneShot(aTicks, iDfc);
	if (r == KErrNone)
		CompleteWrite();
	return r;
}

TInt DPlaybackChannel::Pump() {
	if (iRateHz == KVoiceRateHz)
		return PumpVoice();
	if (NeedsPriming() && iPending && iWords <= KPrimeWords && !MixesTone()) {
		TUint32 elapsed = NKern::TickCount() - iSubmitted;
		TUint32 timeout = NKern::TimerTicks(KPrimeMs);
		if (elapsed < timeout)
			return Prime(timeout - elapsed);
	}
	if (iWords >= KAudioPcmWords || !iPending) {
		if (!Audio::PlaybackReady(iIndex))
			return WaitForBuffer();

		ReportPosition();
		TInt words = Min(iWords, KAudioPcmWords);
		TUint16* buffer = iSamples + iOffset;
		if (iPrimingSpeaker) {
			TInt i = 0;
			while (i < words && !buffer[i])
				++i;
			if (i < words || iEngine.iEffects.iEqualizer.IsEnabled()) {
				if (Audio::WaitForSpeakerGain(&iDfc)) {
					iWaitingForGain = ETrue;
					return KErrNone;
				}
				iPrimingSpeaker = i == words;
				iSubmitted = NKern::TickCount();
				if (iWaitingForGain) {
					iWaitingForGain = EFalse;
					if (iPending && iWords <= KPrimeWords && !MixesTone())
						return Prime(NKern::TimerTicks(KPrimeMs));
				}
			}
		}
		if (HasEffects()) {
			TInt result = ApplyEffects(buffer, words);
			if (result == KErrInUse) {
				if (NKern::TickCount() - iSubmitted >= TUint32(NKern::TimerTicks(KTimeoutMs)))
					return KErrTimedOut;
				return iTimer.OneShot(1, iDfc);
			}
			if (result != KErrNone)
				return result;
		}
		TInt output = words;
		if (MixesTone()) {
			output = KAudioPcmWords;
			memclr(buffer + words, (output - words) * sizeof(TUint16));
			if (!iEngine.iTone.Mix(buffer, output)) {
				iEngine.iTone.End(ETrue);
				if (!iStream)
					return KErrNone;
			}
		}
		TInt r = Audio::WritePlayback(iIndex, buffer, output);
		if (r != KErrNone)
			return r;
		if (!output) {
			++iSilenceBlocks;
			++iConsecutiveSilence;
			return KErrNone;
		}

		iConsecutiveSilence = 0;
		iSubmitted = NKern::TickCount();
		if (iStream)
			iAdvancedWords += words;
		iWords -= words;
		iOffset += words;
		if (!iWords || iOffset == KRingWords)
			iOffset = 0;
		if (iWords >= KQueueWords || !iPending)
			return WaitForBuffer();
	}

	TInt refillMs = iRateHz == 44100 ? 8 : 7;
	TInt r = iWords >= KAudioPcmWords ? WaitForBuffer() : iTimer.OneShot(NKern::TimerTicks(refillMs), iDfc);
	if (r == KErrNone && iPending)
		CompleteWrite();
	return r;
}

void DPlaybackChannel::Refill(TAny* aSelf) {
	DPlaybackChannel& self = *static_cast<DPlaybackChannel*>(aSelf);
	self.CancelRefill();
	TInt r = self.Pump();
	if (self.iStream) {
		if (r != KErrNone) {
			Kern::Printf("Playback %d failed %d at %d", self.iIndex, r, self.iOffset);
			self.Fail(r);
		}
		return;
	}
	if (r != KErrNone || !self.HasTone()) {
		if (self.HasTone())
			self.iEngine.iTone.End(ETrue);
		Audio::ClosePlayback(self.iIndex);
	}
}
