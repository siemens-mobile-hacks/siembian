#ifndef __AUDIO_ENGINE_H__
#define __AUDIO_ENGINE_H__

#include <audio.h>
#include <tone_note.h>

const TInt KPcmBlockFrames = 240;
const TInt KPcmWriteBlocks = 4;
const TInt KEqualizerBands = 5;
const TInt KEqualizerUnityQ12 = 4096;
const TInt KEqualizerMinQ12 = 512;
const TInt KEqualizerMaxQ12 = 16384;

enum TPlaybackKind {
	// Stereo sound with the gains of AudioEngine::SetEqualizer
	EMediaPlayback,
	// Stereo sound of a mixer, which gives the effects with every write
	EMixerPlayback,
	// Stereo sound next to the playback of the mixer
	EOverlayPlayback,
	// Mono sound at 8 kHz for the earpiece
	EVoicePlayback
};

struct TPcmEffects {
	TInt iGainsQ12[KEqualizerBands];
	TBool iResetEqualizer;
	TBool iWidening;
};

// A part of a ring of blocks. A stereo block holds 24-bit samples in 32-bit words: KPcmBlockFrames samples of the left
// channel, then the right one. A voice block holds KAudioReceiverWords 16-bit samples.
struct TPcmWrite {
	const TAny* iRing;
	TInt iRingBlocks;
	TInt iFirstBlock;
	TInt iBlockCount;
	TPcmEffects iEffects;
};

// The engine runs in one queue. Its clients call it only in that queue, and it calls them back there. A callback must
// not call the engine.
class MPlaybackClient {
public:
	// Ends an Open that returned KRequestPending
	virtual void PlaybackOpened(TInt aResult) = 0;
	// The engine does not need the ring any more and takes the next write
	virtual void PlaybackWritten() = 0;
	virtual void PlaybackAdvanced(TInt aBlocks) = 0;
	// The engine closed the stream: KErrDisconnected after a change of the output, or an error
	virtual void PlaybackStopped(TInt aReason) = 0;
};

class DPlaybackChannel;

class TPlaybackStream {
	friend class DPlaybackChannel;
public:
	explicit TPlaybackStream(MPlaybackClient& aClient) : iClient(aClient), iChannel(NULL) {
	}
	IMPORT_C TInt Open(TPlaybackKind aKind, TInt aRateHz);
	IMPORT_C TInt Write(const TPcmWrite& aWrite);
	IMPORT_C TInt Close();
	IMPORT_C void SetMuted(TBool aMuted);
	TBool IsOpen() const {
		return iChannel != NULL;
	}
private:
	MPlaybackClient& iClient;
	DPlaybackChannel* iChannel;
};

class MCaptureClient {
public:
	// One PCM block of KAudioCaptureSamples or one AMR frame. EFalse ends the capture.
	virtual TBool Captured(const TDesC8& aData) = 0;
	// The engine ended the capture: the client refused a block, the microphone was unplugged or the DSP gave no sound
	virtual void CaptureStopped() = 0;
};

class TCaptureStream {
	friend class DCaptureEngine;
public:
	explicit TCaptureStream(MCaptureClient& aClient) : iClient(aClient) {
	}
	IMPORT_C TInt OpenPcm();
	IMPORT_C TInt OpenAmr(TAmrMode aMode);
	IMPORT_C TInt Close();
	IMPORT_C TBool IsOpen() const;
private:
	MCaptureClient& iClient;
};

class MToneClient {
public:
	// Ends a Play that returned KRequestPending
	virtual void ToneStarted(TInt aResult) = 0;
	virtual void ToneEnded() = 0;
};

class TToneStream {
	friend class DToneEngine;
public:
	explicit TToneStream(MToneClient& aClient) : iClient(aClient) {
	}
	// The notes stay in place until the tone ends
	IMPORT_C TInt Play(const TToneNote* aNotes, TInt aCount, TInt aVolume);
	IMPORT_C TInt SetVolume(TInt aVolume);
	IMPORT_C TInt Stop();
	IMPORT_C TBool IsPlaying() const;
private:
	MToneClient& iClient;
};

class AudioEngine {
public:
	IMPORT_C static TDfcQue* DfcQ();
	IMPORT_C static TBool IsActive();
	IMPORT_C static TInt SetEqualizer(const TInt (&aGainsQ12)[KEqualizerBands]);
	IMPORT_C static void SelectRoutes(TAudioOutput aOutput, TAudioInput aInput);
};

#endif
