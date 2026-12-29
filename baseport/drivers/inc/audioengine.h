#ifndef __AUDIO_ENGINE_H__
#define __AUDIO_ENGINE_H__

#include <audio.h>
#include <audiostream.h>
#include <tone_note.h>

// The volume of a stream that follows AudioEngine::SetVolume
const TInt KSharedVolume = -1;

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

// A part of a ring of blocks. A stereo block has the layout of TAudioStreamBuffer. A voice block holds
// KAudioReceiverWords 16-bit samples.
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
	friend class DAudioEngine;
public:
	explicit TPlaybackStream(MPlaybackClient& aClient) : iClient(aClient), iChannel(NULL), iVolume(KSharedVolume) {
	}
	IMPORT_C TInt Open(TPlaybackKind aKind, TInt aRateHz);
	IMPORT_C TInt Write(const TPcmWrite& aWrite);
	IMPORT_C TInt Close();
	IMPORT_C void SetMuted(TBool aMuted);
	// Gives the stream its own speaker volume, before or after Open
	IMPORT_C TInt SetVolume(TInt aVolume);
	TBool IsOpen() const {
		return iChannel != NULL;
	}
private:
	MPlaybackClient& iClient;
	DPlaybackChannel* iChannel;
	TInt iVolume;
};

class MCaptureClient {
public:
	// One PCM block of KAudioCaptureSamples or one AMR frame. EFalse ends the capture.
	virtual TBool Captured(const TDesC8& aData) = 0;
	// The engine closed the stream: KErrAbort after a refused block, KErrDisconnected without the microphone, or an
	// error
	virtual void CaptureStopped(TInt aReason) = 0;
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

// The speaker volume of a tone that plays alone
enum TToneVolume {
	ESharedVolume,
	EOwnVolume
};

class TToneStream {
	friend class DToneEngine;
public:
	TToneStream(MToneClient& aClient, TToneVolume aSpeaker) : iClient(aClient), iSpeaker(aSpeaker) {
	}
	// The notes stay in place until the tone ends
	IMPORT_C TInt Play(const TToneNote* aNotes, TInt aCount, TInt aVolume);
	IMPORT_C TInt SetVolume(TInt aVolume);
	IMPORT_C TInt Stop();
	IMPORT_C TBool IsPlaying() const;
private:
	MToneClient& iClient;
	TToneVolume iSpeaker;
};

class AudioEngine {
public:
	IMPORT_C static TDfcQue* DfcQ();
	IMPORT_C static TBool IsActive();
	// The volume of the streams without their own one, kept for every output
	IMPORT_C static TInt SetVolume(TInt aSpeaker, TInt aReceiver);
	IMPORT_C static TInt SetEqualizer(const TInt (&aGainsQ12)[KEqualizerBands]);
	IMPORT_C static void SelectRoutes(TAudioOutput aOutput, TAudioInput aInput);
};

#endif
