#ifndef __AUDIO_CLIENT_H__
#define __AUDIO_CLIENT_H__

#include <drivers/audiostream.h>

// Waits for the end of every request
class RAudioClient : public RAudioStream {
public:
	TInt StartPlayback(TInt aRateHz, TBool aOverlay = EFalse, TInt aVolume = 0) {
		TPlaybackSetup setup = { aOverlay, aRateHz, aVolume };
		TRequestStatus status;
		RAudioStream::StartPlayback(setup, status);
		User::WaitForRequest(status);
		return status.Int();
	}
	TInt Write(TInt aGainQ12 = KEqualizerUnityQ12) {
		TPcmEffects effects = { { aGainQ12, aGainQ12, aGainQ12, aGainQ12, aGainQ12 }, EFalse, EFalse };
		TRequestStatus status;
		RAudioStream::Write(effects, status);
		User::WaitForRequest(status);
		return status.Int();
	}
	TInt ReadCapture(TDes8& aData) {
		TRequestStatus status;
		RAudioStream::ReadCapture(aData, status);
		User::WaitForRequest(status);
		return status.Int();
	}
	TInt PlayTone(const TToneNote* aNotes, TInt aCount, TInt aVolume = 0) {
		TToneSetup setup = { aNotes, aCount, aVolume };
		TRequestStatus status;
		RAudioStream::PlayTone(setup, status);
		User::WaitForRequest(status);
		return status.Int();
	}
};

#endif
