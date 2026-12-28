#ifndef __SIEMENS_MIDI_CHANNEL_H__
#define __SIEMENS_MIDI_CHANNEL_H__

#include <e32cmn.h>

_LIT(KMidiDevice, "SiemensMidi");

const TInt KMidiMaxPitchCents = 2400;
const TInt KMidiNormalRate = 100000;
const TInt KMidiMinRate = 100;
const TInt KMidiMaxRate = 1000000;

const TInt KMidiDefaultUs = 500000;
const TInt KMidiTempoEvent = 0x51;

inline TInt MidiBpm(TInt aQuarterUs) {
	return Min(2048, Max(4, 60000000 / aQuarterUs));
}

struct TMidiEvent {
	TUint32 iSlot;
	TUint8 iStatus;
	TUint8 iFirst;
	TUint8 iSecond;
	TUint8 iReserved;
	TInt QuarterUs() const {
		return (iFirst << 16) | (iSecond << 8) | iReserved;
	}
	TBool IsPattern() const {
		return iStatus == 0xff && !iFirst && !iSecond;
	}
};

__ASSERT_COMPILE(sizeof(TMidiEvent) == 8);

struct TMidiStart {
	const TDesC8* iSong;
	TUint32 iPosition;
};

enum TMidiChannelControl {
	EMidiVolume,
	EMidiPosition,
	EMidiRepeats,
	EMidiRamp,
	EMidiFade,
	EMidiBalance,
	EMidiRate,
	EMidiPitch,
	EMidiTempo,
	EMidiGetTempo,
	EMidiMessage,
	EMidiPass
};

#ifdef __KERNEL_MODE__
const TInt KDspMidiFrameWords = 256;

TInt DspRestartAudio();
TInt DspLoadMidiBank(TDfcQue* aQueue, void (*aComplete)(TInt));
TInt DspOpenMidi(void (*aOpened)(TInt), TInt aVolume);
TInt DspWriteMidi(const TUint16* aFrame, TDfc* aReady);
TBool DspMidiVoiceGain();
TInt DspMidiRateHz();
TBool DspRecoverMidiIrq();
TInt DspSetMidiVolume(TInt aVolume);
TInt InstallMidi(TDfcQue* aQueue);
void InterruptMidi(TInt aReason);
#else
class RSiemensMidi : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(KMidiDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
	}
	TInt SetVolume(TInt aVolume) {
		return DoControl(EMidiVolume, reinterpret_cast<TAny*>(aVolume));
	}
	TInt SetBalance(TInt aBalance) {
		return DoControl(EMidiBalance, reinterpret_cast<TAny*>(aBalance));
	}
	TInt SetRate(TInt aRate) {
		return DoControl(EMidiRate, reinterpret_cast<TAny*>(aRate));
	}
	TInt SetTempo(TInt aBpm, TInt aQuarterUs = 0) {
		return DoControl(EMidiTempo, reinterpret_cast<TAny*>(aBpm), reinterpret_cast<TAny*>(aQuarterUs));
	}
	TInt Tempo(TBool aOverrideOnly) {
		return DoControl(EMidiGetTempo, reinterpret_cast<TAny*>(aOverrideOnly));
	}
	TInt SetPitch(TInt aCents) {
		return DoControl(EMidiPitch, reinterpret_cast<TAny*>(aCents));
	}
	TInt SendMessage(const TMidiEvent& aEvent) {
		return DoControl(EMidiMessage, const_cast<TMidiEvent*>(&aEvent));
	}
	TInt Pass() {
		return DoControl(EMidiPass);
	}
	TInt PositionSlots() {
		return DoControl(EMidiPosition);
	}
	TInt SetRepeats(TInt aCount, TInt64 aSilenceUs) {
		return DoControl(EMidiRepeats, reinterpret_cast<TAny*>(aCount), &aSilenceUs);
	}
	TInt SetRamp(TInt64 aDurationUs) {
		return DoControl(EMidiRamp, NULL, &aDurationUs);
	}
	TInt FadeOut(TInt64 aDurationUs) {
		return DoControl(EMidiFade, NULL, &aDurationUs);
	}
	void Play(TRequestStatus& aStatus, const TDesC8& aEvents, TMidiStart* aStart = NULL) {
		DoRequest(0, aStatus, const_cast<TDesC8*>(&aEvents), aStart);
	}
	void Stop() {
		DoCancel(1);
	}
};
#endif

#endif
