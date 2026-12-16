#ifndef SIEMENS_TEST_AUDIO_PLAYER_H
#define SIEMENS_TEST_AUDIO_PLAYER_H

#include <e32base.h>

class TAudioObserver {
public:
	virtual void MapcInitComplete(TInt aError, const TTimeIntervalMicroSeconds& aDuration) {
		iError = aError;
		iDuration = aDuration.Int64();
		iInitialized = ETrue;
		CActiveScheduler::Stop();
	}
	virtual void MapcPlayComplete(TInt aError) {
		iError = aError;
		iPlayed = ETrue;
		CActiveScheduler::Stop();
	}
	TInt iError;
	TInt64 iDuration;
	TBool iInitialized;
	TBool iPlayed;
};

class CAudioPlayer : public CBase {
public:
	virtual void Play() = 0;
	virtual void Stop() = 0;
	virtual TInt SetVolume(TInt aVolume) = 0;
	virtual void SetRepeats(TInt, const TTimeIntervalMicroSeconds&) = 0;
	virtual void SetVolumeRamp(const TTimeIntervalMicroSeconds&) = 0;
	virtual const TTimeIntervalMicroSeconds& Duration() = 0;
	virtual TInt MaxVolume() = 0;
};

typedef CAudioPlayer* (*TNewPlayer)(const TDesC&, TAudioObserver&, TInt, TInt, TAny*);

#endif
