#ifndef SIMBA_DEVSOUND_TONE_H
#define SIMBA_DEVSOUND_TONE_H

#include <drivers/audiostream.h>
#include "playback.h"

struct TDtmfLengths {
	TInt iOn;
	TInt iOff;
	TInt iPause;
};

class CToneJob : public CBase {
public:
	CToneJob(TInt aRepeats, TInt64 aSilence) : iRepeats(aRepeats), iSilence(aSilence) {}
	~CToneJob();
	void SetToneL(TInt aFirst, TInt aSecond, TInt64 aDuration);
	void SetDigitsL(const RMessage2& aMessage, const TDtmfLengths& aLengths);
	void SetSequenceL(const RMessage2& aMessage);
	void StartL(TRequestStatus& aStatus, TInt aVolume);
	TBool ContinueL(TRequestStatus& aStatus);
	void SetVolume(TInt aVolume);
	void Cancel();
private:
	TToneNote& AddNoteL(TInt aFirstHz, TInt aSecondHz, TInt aDurationMs);
	void AddKeyL(TInt aFirstHz, TInt aSecondHz, TInt aDurationUs);
	TBool IsFinite() const;
	void RepeatNotes();
	void Play(TRequestStatus& aStatus);
	void Pause(TRequestStatus& aStatus);
	enum TState { EReserve, EPlaying, EGap };
	TInt iRepeats;
	TInt64 iSilence;
	TInt64 iRemaining;
	RTimer iTimer;
	TState iState;
	RPlayback iReservation;
	RAudioStream iStream;
	TInt iVolume;
	TInt iCount;
	TToneNote iNotes[KToneMaxNotes];
};

#endif
