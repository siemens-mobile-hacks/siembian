#ifndef __PMB8876_DSP_H__
#define __PMB8876_DSP_H__

#include <e32cmn.h>

class TDfc;
class TDfcQue;
typedef void (*TAudioOpened)(TInt aResult);

struct TPmb8876DspVersion {
	TUint16 iMaskRom;
	TUint16 iSubsystem;
};

enum TDspMediaOutput {
	EDspLoudspeaker,
	EDspMonoHeadset,
	EDspStereoHeadset,
	EDspMusicCable,
	EDspMediaOutputCount
};

enum TDspCaptureInput {
	EDspInternalMic,
	EDspMonoHeadsetMic,
	EDspStereoHeadsetMic
};

struct TDspEqHistory {
	TUint16 iPass[10];
	TUint16 iLow[10];
};

enum TDspEqualizerBank {
	EDspEq60Hz,
	EDspEq100Hz
};

enum TDspAmrMode {
	EDspAmr475, EDspAmr515, EDspAmr590, EDspAmr670,
	EDspAmr740, EDspAmr795, EDspAmr1020, EDspAmr1220
};

const TInt KDspAmrMaxBytes = 32;

class Pmb8876Dsp {
public:
	IMPORT_C static TInt GetVersion(TPmb8876DspVersion& aVersion);
	IMPORT_C static TInt CheckRuntime();
	IMPORT_C static TInt InitAudio(TDfcQue* aQueue, TAudioOpened aOpened);
	IMPORT_C static TInt LoadMidiBank(TDfcQue* aQueue, TAudioOpened aComplete);
	IMPORT_C static TInt OpenMidi(TAudioOpened aOpened);
	IMPORT_C static TInt WriteMidi(const TUint16* aFrame, TDfc* aReady);
	IMPORT_C static TBool IsMidiChannel(TUint aChannel);
	IMPORT_C static void NotifyPlayback(TUint aChannel, TDfc* aDfc);
	IMPORT_C static TBool WaitForSpeakerGain(TDfc* aReady);
	IMPORT_C static TInt OpenCapture();
	IMPORT_C static TInt OpenCapture(TDspCaptureInput aInput);
	IMPORT_C static TInt OpenAmrCapture(TDspAmrMode aMode, TDspCaptureInput aInput);
	IMPORT_C static TInt OpenAmrCapture(TDspAmrMode aMode);
	IMPORT_C static TInt ReadAmrFrame(TDes8& aFrame);
	IMPORT_C static void NotifyCapture(TDfc* aReady);
	IMPORT_C static TInt ReadCapture(TInt16* aSamples, TInt aCapacity);
	IMPORT_C static TInt CloseCapture();
	IMPORT_C static TInt OpenTone();
	IMPORT_C static TInt SetTone(TInt aFirst, TInt aSecond, TInt aThird);
	IMPORT_C static TInt SetTone(TInt aFirst, TInt aSecond, TInt aThird, TInt aGainQ15);
	IMPORT_C static TInt ReadEqHistory(TDspEqHistory& aState);
	IMPORT_C static TInt WriteEqHistory(const TDspEqHistory& aState);
	IMPORT_C static TInt SetStereoWidening(TBool aEnabled);
	IMPORT_C static void SetMediaOutput(TDspMediaOutput aOutput);
	IMPORT_C static TInt OpenPlayback();
	IMPORT_C static TInt OpenReceiver();
	IMPORT_C static TInt OpenHandsetSpeech();
	IMPORT_C static TInt OpenSpeechCapture();
	IMPORT_C static TInt CloseHandsetSpeech();
	IMPORT_C static TInt SetPlaybackVolume(TInt aSpeaker, TInt aReceiver);
	IMPORT_C static TInt PreparePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords);
	IMPORT_C static TInt PublishPlayback(TUint aChannel);
	IMPORT_C static TInt WritePlayback(const TUint16* aSamples, TInt aWords);
	IMPORT_C static TBool PlaybackReady();
	IMPORT_C static TInt ClosePlayback();
	IMPORT_C static TInt SetPlaybackGain(TUint aChannel, TInt aGainQ15);
	IMPORT_C static TInt OpenPlayback(TUint aChannel, TInt aRateHz);
	IMPORT_C static TInt WritePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords);
	IMPORT_C static TBool PlaybackReady(TUint aChannel);
	IMPORT_C static TInt SetPlaybackEqualizer(const TInt (&aGainQ12)[5]);
	IMPORT_C static TInt SetPlaybackEqualizer(const TInt (&aGainQ12)[5], TDspEqualizerBank aBank);
	IMPORT_C static TInt SetPlaybackFilter(const TInt16 (*aSections)[3][6], TBool aRestoreGain);
	IMPORT_C static TInt OpenStereoOverlay();
	IMPORT_C static TInt ChangeSecondaryRate(TInt aRateHz);
	IMPORT_C static TInt CheckPlaybackProcessed(TUint aChannel);
	IMPORT_C static TInt ClosePlayback(TUint aChannel);
	IMPORT_C static TInt ReadData(TUint16 aAddress, TUint16* aResult, TInt aWords);
};

const TInt KDspCaptureSamples = 1280;
const TInt KDspPcmWords = 640;
const TInt KDspReceiverWords = 160;
const TUint16 KDspMidiFlag = 1 << 10;
const TInt KDspMidiFrameWords = 256;
void DspDispatchAudio(TAny* aPtr);
TInt DspInit();
TInt DspRestart();
TInt DspCommand(TInt aPipe, TUint16 aCommand, const TUint16* aParams, TInt aWords);
TPtrC8 DspUserRom(TUint16 aMask);

#endif
