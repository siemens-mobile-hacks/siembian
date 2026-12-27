#ifndef SIMBA_DEVSOUND_PLAYBACK_H
#define SIMBA_DEVSOUND_PLAYBACK_H

#include <e32base.h>

_LIT(KMixerName, "!SimbaPlayback");

enum TPlaybackRequest {
	EQueue,
	EWaitForDrain,
	ERemove,
	EConfigure,
	EPosition,
	EPause,
	EGain,
	EReserveCapture,
	EReserveTone,
	EOpenMediaEffect,
	ESetMediaEffect,
	EWatchMediaEffect,
	ECancelMediaEffect
};

enum TEffectType { EEqualizer, EWidening, EBassBoost, EReverb, EEffectCount };

struct TReverb {
	TInt iDecayHF;
	TInt iDecayHFMin;
	TInt iDecayHFMax;
	TInt iDecayMs;
	TInt iDecayMin;
	TInt iDecayMax;
	TInt iDensity;
	TInt iDiffusion;
	TInt iReflections;
	TInt iReflectionsMin;
	TInt iReflectionsMax;
	TInt iReflectionsDelay;
	TInt iReflectionsDelayMax;
	TInt iReverbDelay;
	TInt iReverbDelayMax;
	TInt iReverb;
	TInt iReverbMin;
	TInt iReverbMax;
	TInt iRoom;
	TInt iRoomMin;
	TInt iRoomMax;
	TInt iRoomHF;
	TInt iRoomHFMin;
	TInt iRoomHFMax;
	TInt iDelayMax;
};

const TReverb KDefaultRoom = {
	50, 10, 200, 1000, 100, 20000, 100, 100, -10000, -10000, 1000,
	20, 60, 40, 100, -10000, -10000, 2000, 0, -10000, 0, -10000, -10000, 0, 160
};

struct TMediaEffect {
	TBool iEnabled;
	TBool iWritable;
	TInt iWidth;
	TInt iLevel[5];
	TReverb iRoom;
};

struct TEffectChange {
	TMediaEffect iState;
	TUint iParameters;
	TBool iEnabledChanged;
	TBool iRightsChanged;
};

enum TPlaybackRate {
	ERate8000 = 1,
	ERate32000 = 16,
	ERate44100 = 32,
	ERate48000 = 64
};

const TInt KMonoBytes = 2048;
const TInt KStereoBytes = 4096;
const TInt KMaxVolume = 10;
const TInt KUnity = 16384;

class RPlayback : public RSessionBase {
public:
	TInt Open(TInt aRate, TInt aChannels, TBool aPrebuffer);
	void ReserveToneL(TBool aFinite, TRequestStatus& aStatus);
	void ReserveCaptureL(TRequestStatus& aStatus);
	void Submit(const TDesC8& aSamples, TBool aLast, TRequestStatus& aStatus);
	void WaitForDrain(TRequestStatus& aStatus);
	void Stop();
	TInt Pause(TBool aPaused);
	TInt SetGain(TInt aVolume, TInt aLeft);
	TInt SamplesPlayed();
	void OpenMediaEffectL(TDes8& aState, TEffectType aType);
	void SetMediaEffectL(const TMediaEffect& aState);
	void WatchMediaEffect(TDes8& aChange, TRequestStatus& aStatus);
	void CancelMediaEffect();
private:
	TInt Connect();
};

#endif
