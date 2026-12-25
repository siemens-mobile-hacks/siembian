#ifndef __AUDIOPLAYER_H__
#define __AUDIOPLAYER_H__

#include <e32base.h>

// The part of the audio player that the tests use. The names and the layout follow mdaaudiosampleplayer.h.
class CMdaServer;

class MMdaAudioPlayerCallback {
public:
	virtual void MapcInitComplete(TInt aError, const TTimeIntervalMicroSeconds& aDuration) = 0;
	virtual void MapcPlayComplete(TInt aError) = 0;
};

class CMdaAudioPlayerUtility : public CBase {
public:
	IMPORT_C static CMdaAudioPlayerUtility* NewFilePlayerL(const TDesC& aFile, MMdaAudioPlayerCallback& aCallback,
		TInt aPriority, TInt aPreference, CMdaServer* aServer = NULL);
	virtual void Play() = 0;
	virtual void Stop() = 0;
	virtual TInt SetVolume(TInt aVolume) = 0;
	virtual void SetRepeats(TInt aCount, const TTimeIntervalMicroSeconds& aSilence) = 0;
	virtual void SetVolumeRamp(const TTimeIntervalMicroSeconds& aDuration) = 0;
	virtual const TTimeIntervalMicroSeconds& Duration() = 0;
	virtual TInt MaxVolume() = 0;
	IMPORT_C TInt Pause();
	IMPORT_C TInt GetPosition(TTimeIntervalMicroSeconds& aPosition);
	IMPORT_C void SetPosition(const TTimeIntervalMicroSeconds& aPosition);
};

#endif
