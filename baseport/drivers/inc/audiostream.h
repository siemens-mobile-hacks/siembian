#ifndef __AUDIO_STREAM_H__
#define __AUDIO_STREAM_H__

#include <e32cmn.h>
#include "tone_note.h"
#ifndef __KERNEL_MODE__
#include <e32std.h>
#endif

const TInt KPcmBlockFrames = 240;
const TInt KPcmBlockWords = 2 * KPcmBlockFrames;
const TInt KPcmWriteBlocks = 4;
const TInt KEqualizerBands = 5;
const TInt KEqualizerUnityQ12 = 4096;
const TInt KEqualizerMinQ12 = 512;
const TInt KEqualizerMaxQ12 = 16384;
const TInt KSpeakerMaxVolume = 15;

struct TPcmEffects {
	TInt iGainsQ12[KEqualizerBands];
	TBool iResetEqualizer;
	TBool iWidening;
};

_LIT(KAudioStreamFile, "audiostream.ldd");
_LIT(KAudioStreamDevice, "AudioStream");

const TInt KAudioCapturePcm = -1;

// A block holds 24-bit samples in 32-bit words: KPcmBlockFrames samples of the left channel, then the right one
struct TAudioStreamBuffer {
	TInt32 iSamples[KPcmWriteBlocks * KPcmBlockWords];
	volatile TUint32 iPlayedBlocks;
};

struct TPlaybackSetup {
	TBool iOverlay;
	TInt iRateHz;
	TInt iVolume;
};

struct TToneSetup {
	const TToneNote* iNotes;
	TInt iCount;
	TInt iVolume;
};

enum TAudioStreamControl {
	EAudioMapBuffer,
	EAudioSetVolume,
	EAudioSetToneVolume,
	EAudioStartCapture,
	EAudioStop
};

enum TAudioStreamRequest {
	EAudioStartPlayback,
	EAudioWrite,
	EAudioReadCapture,
	EAudioPlayTone
};

#ifndef __KERNEL_MODE__
// One channel carries one sound: a playback, a capture or a tone. It has one request at a time.
class RAudioStream : public RBusLogicalChannel {
public:
	TInt Open() {
		TInt r = User::LoadLogicalDevice(KAudioStreamFile);
		if (r != KErrNone && r != KErrAlreadyExists)
			return r;
		return DoCreate(KAudioStreamDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
	}
	TInt MapBuffer(TAudioStreamBuffer*& aBuffer) {
		return DoControl(EAudioMapBuffer, &aBuffer);
	}
	void StartPlayback(const TPlaybackSetup& aSetup, TRequestStatus& aStatus) {
		DoRequest(EAudioStartPlayback, aStatus, const_cast<TPlaybackSetup*>(&aSetup));
	}
	// Plays the whole buffer. The request ends when the buffer is free again.
	void Write(const TPcmEffects& aEffects, TRequestStatus& aStatus) {
		DoRequest(EAudioWrite, aStatus, const_cast<TPcmEffects*>(&aEffects));
	}
	TInt SetVolume(TInt aVolume) {
		return DoControl(EAudioSetVolume, reinterpret_cast<TAny*>(aVolume));
	}
	// Records PCM at 8 kHz or AMR in the given mode
	TInt StartCapture(TInt aAmrMode) {
		return DoControl(EAudioStartCapture, reinterpret_cast<TAny*>(aAmrMode));
	}
	void ReadCapture(TDes8& aData, TRequestStatus& aStatus) {
		DoRequest(EAudioReadCapture, aStatus, &aData);
	}
	// The request ends with the tone
	void PlayTone(const TToneSetup& aSetup, TRequestStatus& aStatus) {
		DoRequest(EAudioPlayTone, aStatus, const_cast<TToneSetup*>(&aSetup));
	}
	TInt SetToneVolume(TInt aVolume) {
		return DoControl(EAudioSetToneVolume, reinterpret_cast<TAny*>(aVolume));
	}
	// Ends the sound and cancels the request
	TInt Stop() {
		return DoControl(EAudioStop);
	}
};
#endif

#endif
