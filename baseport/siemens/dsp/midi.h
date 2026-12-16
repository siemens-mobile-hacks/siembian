#ifndef __SIEMENS_MIDI_H__
#define __SIEMENS_MIDI_H__

#include <e32cmn.h>

class TMidiSynth {
public:
	void Reset(TInt aRateHz = 32000);
	TBool EndPass();
	void StartSlot(TUint16* aWords, TInt aVolume = 15, TInt aBalance = 0, TInt aPitchCents = 0);
	TInt Event(TUint8 aStatus, TUint8 aFirst, TUint8 aSecond);
	static void ReleaseFrame(TUint16* aFrame);
private:
	struct TChannel {
		TUint8 iProgram;
		TUint8 iVolume;
		TUint8 iPan;
		TBool iPanSet;
		TBool iSustain;
		TInt iBend;
	};
	struct TVoice {
		TUint8 iChannel;
		TUint8 iKey;
		TUint8 iVelocity;
		TBool iHeld;
		const TUint16* iInstrument;
	};
	void ResetPass();
	TUint16* Append(TInt aCount, TInt aLast);
	TInt NoteOn(TInt aChannel, TInt aKey, TInt aVelocity);
	TInt NoteOff(TInt aChannel, TInt aKey);
	TInt Update(TInt aChannel, TInt aControl, TInt& aVoice);
	TUint16 Level(TInt aVelocity, TInt aVolume) const;
	TInt BalancedPan(TInt aPan) const;
	void Pan(TUint16* aWords, TInt aIndex);
	void Volume(TUint16* aWords, TInt aIndex);
	TUint16 Frequency(TInt aKey, TInt aBend, TInt aCents) const;
	void Pitch(TUint16* aWords, TInt aIndex);
	static const TInt KVoices = 64;
	TChannel iChannels[16];
	TVoice iVoices[KVoices];
	TInt iRateHz;
	TInt iNext;
	TInt iUpdate;
	TInt iMasterVolume;
	TInt iVolumeVoice;
	TInt iBalance;
	TInt iPanVoice;
	TInt iPitchVoice;
	TInt iPitchCents;
	TUint16* iWords;
	TInt iLength;
	TInt iLast;
};

#endif
