#ifndef __AUDIO_ENGINE_PRIVATE_H__
#define __AUDIO_ENGINE_PRIVATE_H__

#include <kernel/kernel.h>
#include <audioengine.h>
#include "equalizer.h"

const TInt KVoiceRateHz = 8000;
const TInt KPrimeWords = KPcmWriteBlocks * KPcmBlockWords;
const TInt KQueueWords = 12 * KAudioPcmWords;
const TInt KRingWords = KQueueWords + KPrimeWords;
__ASSERT_COMPILE(KRingWords % KAudioPcmWords == 0);
__ASSERT_COMPILE(KRingWords % KPrimeWords == 0);

class DAudioEngine;

// The equalizer of the speaker. The DSP runs it when it can, and the CPU otherwise.
class TSpeakerEffects {
public:
	static TBool AreGainsValid(const TInt (&aGainsQ12)[KEqualizerBands]);
	void Reset();
	TInt RestartEqualizer(TEqualizerBank aBank);
	TInt Filter(TUint16* aBuffer, TInt aWords, TBool aRate44, TEqualizerBank aBank, TBool aCanUseDsp);
	TEqualizer iEqualizer;
private:
	TInt iDspGains[KEqualizerBands];
	TBool iDspActive;
	TBool iSoftwareHistory;
	TBool iSoftwareOnly;
};

class DPlaybackChannel {
	friend class DAudioEngine;
	friend class DToneEngine;
public:
	DPlaybackChannel(DAudioEngine& aEngine, TDfcQue* aQueue, TUint aIndex);
	TInt Open(TPlaybackStream& aStream, TPlaybackKind aKind, TInt aRateHz);
	void OpenCompleted(TInt aResult);
	TInt Write(const TPcmWrite& aWrite);
	void SetMuted(TBool aMuted);
	TInt Stop();
	void Disconnect();
	TBool IsOpen() const {
		return iStream != NULL;
	}
	TBool IsOpen(TPlaybackKind aKind) const {
		return iStream && iKind == aKind;
	}
	TBool CanAddOverlay() const;
private:
	enum TOpenState { EReady, EWaitingForOpen, EPriming };
	static void Refill(TAny* aSelf);
	TInt CheckKind(TPlaybackKind aKind, TInt aRateHz) const;
	TBool HasTone() const;
	TBool MixesTone() const;
	TBool HasEffects() const;
	TBool NeedsPriming() const;
	void FinishOpen(TInt aResult);
	void Fail(TInt aReason);
	void Detach();
	TInt Pump();
	TInt PumpVoice();
	TInt Prime(TUint32 aTicks);
	TInt WaitForBuffer();
	void CancelRefill();
	void CompleteWrite();
	void ReportPosition();
	TInt ApplyEffects(TUint16* aBuffer, TInt aWords);
	DAudioEngine& iEngine;
	TUint iIndex;
	NTimer iTimer;
	TDfc iDfc;
	TPlaybackStream* iStream;
	TPlaybackKind iKind;
	TInt iRateHz;
	TOpenState iOpening;
	TBool iMuted;
	TBool iPrimingSpeaker;
	TBool iWaitingForGain;
	TBool iPending;
	TPcmWrite iVoice;
	TUint32 iSubmitted;
	TUint32 iStarted;
	TInt iSilenceBlocks;
	TInt iConsecutiveSilence;
	TInt iWrites;
	TInt iOffset;
	TInt iWords;
	TInt iAdvancedWords;
	TPcmEffects iEffects[KRingWords / KPrimeWords];
	TUint16 iSamples[KRingWords];
};

class DToneEngine {
public:
	DToneEngine(DAudioEngine& aEngine, TDfcQue* aQueue);
	TInt Play(TToneStream& aStream, const TToneNote* aNotes, TInt aCount, TInt aVolume);
	TInt SetVolume(const TToneStream& aStream, TInt aVolume);
	TInt Stop(const TToneStream& aStream);
	TInt Interrupt();
	void OpenCompleted(TInt aResult);
	void End(TBool aNotify);
	TBool Mix(TUint16* aBuffer, TInt aWords);
	TInt Apply() const;
	TInt Silence();
	TBool IsPlaying(const TToneStream& aStream) const {
		return iStream == &aStream;
	}
	TBool UsesPcm() const {
		return iStream && iSoftware;
	}
	TBool HasOwnVolume() const {
		return iStream && iStream->iSpeaker == EOwnVolume;
	}
	TBool IsDraining() const {
		return iDraining;
	}
	DPlaybackChannel* iChannel;
private:
	static void Advance(TAny* aSelf);
	TInt SetNotes(const TToneNote* aNotes, TInt aCount, TInt aRateHz);
	void SetGain(TInt aVolume);
	TInt Begin();
	TBool NextNote();
	TInt StartNote();
	DAudioEngine& iEngine;
	NTimer iTimer;
	TDfc iDfc;
	TToneStream* iStream;
	TBool iStarting;
	TBool iDraining;
	TBool iSoftware;
	const TToneNote* iNotes;
	TInt iCount;
	TInt iIndex;
	TInt iReturns;
	TInt iGainQ15;
	TInt iRateHz;
	TInt iRemaining;
	TInt iTail;
	TInt iPhase[2];
	TInt iFrequency[2];
};

class DCaptureEngine {
public:
	explicit DCaptureEngine(TDfcQue* aQueue);
	TInt OpenPcm(TCaptureStream& aStream);
	TInt OpenAmr(TCaptureStream& aStream, TAmrMode aMode);
	TInt Stop(const TCaptureStream& aStream);
	void SelectInput(TAudioInput aInput);
	TBool IsOpen() const {
		return iStream != NULL;
	}
	TBool IsOpen(const TCaptureStream& aStream) const {
		return iStream == &aStream;
	}
private:
	static void Ready(TAny* aSelf);
	TInt Begin(TCaptureStream& aStream, TBool aAmr);
	TInt Arm();
	void Disarm();
	TInt Deliver();
	TInt Close();
	void Abort(TInt aReason);
	TCaptureStream* iStream;
	TBool iAmr;
	TAudioInput iRequestedInput;
	TAudioInput iInput;
	TDfc iReady;
	NTimer iTimer;
	TInt16 iSamples[KAudioCaptureSamples];
};

class DAudioEngine : public DBase {
public:
	explicit DAudioEngine(TDfcQue* aQueue);
	static void AudioOpened(TInt aResult);
	TInt OpenPlayback(TPlaybackStream& aStream, TPlaybackKind aKind, TInt aRateHz);
	void SelectRoutes(TAudioOutput aOutput, TAudioInput aInput);
	TInt UpdateVolume();
	TDfcQue* iQueue;
	TAudioOutput iOutput;
	TInt iSpeakerVolume[EAudioOutputCount];
	TInt iReceiverVolume;
	DPlaybackChannel iPrimary;
	DPlaybackChannel iSecondary;
	TSpeakerEffects iEffects;
	DToneEngine iTone;
	DCaptureEngine iCapture;
private:
	TInt SpeakerVolume() const;
};

extern DAudioEngine* TheEngine;

#endif
