#ifndef __AUDIO_H__
#define __AUDIO_H__

#include <e32cmn.h>

class TDfc;
class TDfcQue;
typedef void (*TAudioOpened)(TInt aResult);

enum TAudioOutput {
	EAudioLoudspeaker,
	EAudioMonoHeadset,
	EAudioStereoHeadset,
	EAudioMusicCable,
	EAudioOutputCount
};

enum TAudioInput {
	EAudioInternalMic,
	EAudioMonoHeadsetMic,
	EAudioStereoHeadsetMic
};

struct TEqualizerHistory {
	TUint16 iPass[10];
	TUint16 iLow[10];
};

enum TEqualizerBank {
	EEqualizer60Hz,
	EEqualizer100Hz
};

enum TAmrMode {
	EAmr475, EAmr515, EAmr590, EAmr670,
	EAmr740, EAmr795, EAmr1020, EAmr1220
};

const TInt KAmrFrameMaxBytes = 32;
const TInt KAudioCaptureSamples = 1280;
const TInt KAudioPcmWords = 640;
const TInt KAudioReceiverWords = 160;
const TInt KAudioUnityGainQ15 = 32768;

// The sound paths of the phone. An open that returns KRequestPending ends in the callback given to Init.
class Audio {
public:
	IMPORT_C static TInt CheckRuntime();
	IMPORT_C static TInt Init(TDfcQue* aQueue, TAudioOpened aOpened);
	IMPORT_C static void SetOutput(TAudioOutput aOutput);
	IMPORT_C static TInt SetPlaybackVolume(TInt aSpeaker, TInt aReceiver);

	IMPORT_C static TInt OpenPlayback(TUint aChannel = 0, TInt aRateHz = 48000);
	IMPORT_C static TInt OpenStereoOverlay();
	IMPORT_C static TInt OpenReceiver();
	IMPORT_C static TInt ClosePlayback(TUint aChannel = 0);
	IMPORT_C static TBool IsMidiChannel(TUint aChannel);
	IMPORT_C static TBool PlaybackReady(TUint aChannel);
	IMPORT_C static void NotifyPlayback(TUint aChannel, TDfc* aDfc);
	IMPORT_C static TInt PreparePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords);
	IMPORT_C static TInt PublishPlayback(TUint aChannel);
	IMPORT_C static TInt WritePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords);
	IMPORT_C static TBool WaitForSpeakerGain(TDfc* aReady);

	IMPORT_C static TInt SetPlaybackEqualizer(const TInt (&aGainQ12)[5], TEqualizerBank aBank);
	IMPORT_C static TInt ReadEqHistory(TEqualizerHistory& aState);
	IMPORT_C static TInt WriteEqHistory(const TEqualizerHistory& aState);
	IMPORT_C static TInt SetStereoWidening(TBool aEnabled);

	IMPORT_C static TInt OpenTone();
	IMPORT_C static TInt SetTone(TInt aFirst, TInt aSecond, TInt aThird, TInt aGainQ15 = KAudioUnityGainQ15);

	IMPORT_C static TInt OpenCapture(TAudioInput aInput);
	IMPORT_C static TInt OpenAmrCapture(TAmrMode aMode, TAudioInput aInput);
	IMPORT_C static void NotifyCapture(TDfc* aReady);
	IMPORT_C static TInt ReadCapture(TInt16* aSamples, TInt aCapacity);
	IMPORT_C static TInt ReadAmrFrame(TDes8& aFrame);
	IMPORT_C static TInt CloseCapture();

	IMPORT_C static TInt OpenHandsetSpeech();
	IMPORT_C static TInt CloseHandsetSpeech();
};

#endif
