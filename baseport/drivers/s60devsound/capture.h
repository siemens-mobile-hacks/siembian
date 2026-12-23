#ifndef SIMBA_DEVSOUND_CAPTURE_H
#define SIMBA_DEVSOUND_CAPTURE_H

#include "audio_channel.h"
#include "playback.h"

const TInt KCaptureBytes = 2560;
const TInt KAmrBytes = 32;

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
	void StartL(TInt aMode, TInt aPreference);
	void NextL();
	void PauseL();
	void Deliver();
	TInt iSamples;
private:
	void DoCancel();
	void RunL();
	TInt RunError(TInt aError);
	void Close();
	void ReadL();
	enum TState { EReserve, EPreroll, ERoute, EStart, ERead, EReady, EOutstanding, ELast, EFailed };
	TState iState;
	RMessage2& iBuffer;
	RMessage2& iError;
	RPlayback iReservation;
	RTimer iPreroll;
	TUint32 iStartTick;
	RAudioChannel iDriver;
	RAudioIsc iIsc;
	RChunk iChunk;
	TLinAddr iRing;
	TInt iOffset;
	TInt iFailure;
	TInt iMode;
	TInt iBytes;
	TBool iShared;
	enum { KQueueFrames = 16 };
	TUint8 iFrames[KQueueFrames][KAmrBytes];
	TInt iHead;
	TInt iQueued;
};

#endif
