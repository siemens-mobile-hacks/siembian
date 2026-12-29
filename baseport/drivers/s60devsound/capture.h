#ifndef SIMBA_DEVSOUND_CAPTURE_H
#define SIMBA_DEVSOUND_CAPTURE_H

#include <drivers/audiostream.h>
#include "playback.h"

const TInt KAmrBytes = 32;
const TInt KCaptureBytes = 2560;

struct TBufferEvent {
	TInt iSize;
	TInt iLast;
	TInt iCapacity;
	TBool iNewChunk;
};

class CCapture : public CActive {
public:
	CCapture(RMessage2& aBuffer, RMessage2& aError);
	~CCapture();
	// The capture begins aDelayUs after the call or later
	void StartL(TInt aMode, TInt aDelayUs);
	void NextL();
	void PauseL();
	void Deliver();
	TInt iSamples;
private:
	void DoCancel();
	void RunL();
	TInt RunError(TInt aError);
	void Close();
	void Read();
	enum TState { EReserve, EDelay, ERead, EReady, EOutstanding, ELast, EFailed };
	TState iState;
	RMessage2& iBuffer;
	RMessage2& iError;
	RPlayback iReservation;
	RTimer iTimer;
	TInt iDelayUs;
	TUint32 iStartTick;
	RAudioStream iStream;
	RChunk iChunk;
	TPtr8 iData;
	TInt iMode;
	TInt iBytes;
	TInt iFailure;
	TBool iShared;
};

#endif
