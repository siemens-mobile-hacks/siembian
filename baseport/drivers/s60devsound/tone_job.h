#ifndef SIMBA_DEVSOUND_TONE_H
#define SIMBA_DEVSOUND_TONE_H

#include "audio_channel.h"
#include "playback.h"

struct TDtmfLengths {
	TInt iOn;
	TInt iOff;
	TInt iPause;
};

class CToneJob : public CBase {
public:
	CToneJob(TInt aRepeats, TInt64 aSilence) : iFinite(aRepeats >= 0), iRepeats(aRepeats), iSilence(aSilence) {}
	~CToneJob();
	void SetToneL(TInt aFirst, TInt aSecond, TInt64 aDuration);
	void SetDigitsL(const RMessage2& aMessage, const TDtmfLengths& aLengths);
	void SetSequenceL(const RMessage2& aMessage);
	void StartL(TRequestStatus& aStatus, TInt aVolume);
	TBool ContinueL(TRequestStatus& aStatus);
	void SetVolumeL(TInt aVolume);
	void Cancel();
private:
	void Begin(TInt aUnit);
	void AppendDigitL(TUint8 aDigit, TInt aDuration);
	void OpenL(TRequestStatus& aStatus);
	void PlayL(TRequestStatus& aStatus);
	enum TState { EOpen, EVolume, EEnable, EStart, EPlaying, EDisable, EStopping, EGap, EHolding, EReserve };
	TBool iFinite;
	TInt iRepeats;
	TInt64 iSilence;
	TInt64 iRemaining;
	TInt64 iHold;
	RTimer iTimer;
	TState iState;
	RPlayback iReservation;
	RAudioIsc iIsc;
	TBuf8<2048> iPacket;
	TInt iVolume;
	TBool iStandalone;
};

#endif
