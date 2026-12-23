#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>
#include <pasic.h>
#include <D1094XX.h>
#include "audio_script.h"
#include "sound_hal.h"
#include "midi_channel.h"

#include "equalizer_module.h"

#ifdef DSP_JTAB_MODULES
namespace Equalizer {
#include <equalizer.teak.inc>
const TDspJTabModule KModule = { KJob, KEntry, KProgram, sizeof(KProgram) / sizeof(TUint16) };
}
#endif

static const TUint16 KPcmFlag[] = { 1 << 8, 1 << 7 };
static const TUint16 KPcmCommand[] = { 45, 49 };
static const TUint16 KPcmAddress[] = { 0xd6db, 0xd95b };
const TUint16 KSharedBase = 0xd000;
const TUint8 KPlaySpk = 0;
const TUint8 KPlayWired = 1;
const TUint8 KHsetMono = 7;
const TUint8 KHsetSt = 8;
const TUint8 KMusicCable = 19;
const TUint8 KCall = 1;
const TUint8 KSse160 = 4;
const TInt KMidiWords = 0x500;
const TUint16 KMidiAddress = 0x4b6d;
const TUint8 KPcm0 = 10;
const TUint8 KSrtDsp = 12;
const TUint8 KStdHand = 0;
const TUint8 KStdHdsfre = 2;
const TInt KMaxVolumeStep = 15;
const TUint8 KFreq8 = 0;
const TUint8 KMono = 0;
const TUint16 KUpdateAfe = 52;
const TUint16 KVrxCtrl1 = 3;
const TUint16 KAfeOutput = 6;
const TUint16 KSampleRateConverter = 0x6006;
const TUint8 KFreq16 = 3;
const TUint8 KFreq32 = 6;
const TUint8 KFreq44 = 7;
const TUint8 KFreq48 = 8;
const TUint16 KToneGroupInput = 4;
const TUint8 KStereo = 1;

struct TPcmConfig {
	TUint16 iWords;
	TUint16 iAddress;
	TUint16 iActive;
	TUint16 iThreshold;
	TInt iGainQ15;
	TUint8 iRateSelector;
	TBool iMidi;
	TBool iFilter;
	TBool iEqualizer;
	TBool iWidening;
	TDspEqualizerBank iBank;
	TBool iRestoreGain;
	TBool iPrepared;
	TBool iWrapping;
	TBool iStarted;
	TBool iOpen;
};

class TAudioWait {
public:
	TAudioWait(TDfcQue* aQueue, TAudioOpened aOpened);
	static void Resume(TAny* aSelf);
	void Cancel();
	void CompleteGain();
	NTimer iTimer;
	TDfc iDfc;
	TAudioScript iScript;
	TAudioOpened iOpened;
	TAudioOpened iMidiOpened;
	TBool iOpening;
	TBool iVolumeChanged;
	TBool iGainPending;
	TDfc* iGainReady;
};

static TAudioWait* TheWait;
static const TUint16 KMidiBank[] = {
#include <el71-midi.inc>
};
const TInt KBankWords = sizeof(KMidiBank) / sizeof(TUint16);
const TInt KMidiTimeoutMs = 100;
const TUint16 KMidiMailbox = 0xd5db;
const TUint16 KMidiReady = 0xffff;
const TUint16 KMidiUpload = 28;
static volatile TUint16* const TheMailbox = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + (KMidiMailbox - KSharedBase);

class TMidiUpload {
public:
	TMidiUpload(TDfcQue* aQueue, TAudioOpened aComplete);
	TInt Submit();
	static void Advance(TAny* aSelf);
	NTimer iTimer;
	TDfc iDfc;
	TAudioOpened iComplete;
	TInt iOffset;
	TUint16 iLength;
};

static TMidiUpload* TheUpload;
static TDfc* ThePlaybackDfc[2];
static TDfc* TheMidiDfc;
enum TBankState { EBankEmpty, EBankLoaded, EBankFailed };
static TBankState TheBankState;
static TInt TheMidiVolume = -1;
static TBool TheMidiVoiceGain;
static TAudioJobs TheJobs;
static TPcmConfig ThePcm[2];
static TUint8 TheOutputRate;
static TBool ThePlaybackOpen;
static TUint16 TheCaptureFlag;
static TDspCaptureInput TheCaptureInput;
static TDfc* TheCaptureDfc;
const TUint16 KPcmCaptureFlag = 1 << 6;
const TUint16 KAmrCaptureFlag = 1 << 14;
const TUint16 KAmrAddress = 0xd0f0;
const TUint16 KConfAux = 25;
const TUint16 KPcmRecord = 0x10;
const TUint16 KPcmRecordGain = 0x7fff;
const TUint16 KSpeechToneJob = 0x4007;
enum TPlaybackRoute { ESpeakerPcm, EReceiverPcm, ELocalTone, EMidi, EHandsetSpeech };
static TPlaybackRoute TheRoute;
static TDspMediaOutput TheRequestedOutput;
static TDspMediaOutput TheOutput;
static TAudioScript::TModel TheModel;
static TBool TheAspActive;
static TToneRoute TheTone;
static TInt TheMediaVolume[EDspMediaOutputCount];
static TInt TheReceiverVolume;
static const TInt KI2sPins[] = {
	GPIO_I2S2_CLK0, GPIO_I2S2_RX, GPIO_I2S2_TX, GPIO_I2S2_WA0, GPIO_I2S2_CLK1, GPIO_I2S2_WA1
};
const TInt KI2sPinCount = sizeof(KI2sPins) / sizeof(TInt);
static TUint32 TheSavedPins[KI2sPinCount];

static void AcquirePins() {
	const TUint32 KInput = GPIO_IS_ALT0 | GPIO_PS_ALT | GPIO_DIR_IN | GPIO_PDPU_PULLUP | GPIO_ENAQ_ON;
	const TUint32 KOutput = GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_DIR_OUT | GPIO_PPEN_PUSHPULL |
		GPIO_PDPU_PULLUP | GPIO_ENAQ_OUTPUT_ENABLED;
	for (TInt i = 0; i < KI2sPinCount; ++i) {
		TInt pin = KI2sPins[i];
		TheSavedPins[i] = GPIO_PIN(pin);
		GPIO_PIN(pin) = pin == GPIO_I2S2_RX ? KInput : KOutput;
	}
}

static void ReleasePins() {
	for (TInt i = 0; i < KI2sPinCount; ++i)
		GPIO_PIN(KI2sPins[i]) = TheSavedPins[i];
}

static TInt ConfigurePcm(TUint aChannel, TBool aActive) {
	TPcmConfig& config = ThePcm[aChannel];
	TUint16 params[] = { config.iWords, config.iAddress, TUint16(aActive ? config.iActive : 0), config.iThreshold };
	return DspCommand(2, KPcmCommand[aChannel], params, 4);
}

TInt DspConfigureAudioJob(const TUint16* aArgs, TInt aWords) {
	if (ThePcm[0].iEqualizer) {
		TUint16 job = aArgs[1] & 0x7f;
		if (job == 0x0f || job == 0x10 || job == 0x51)
			return KErrInUse;
	}
	TInt r = DspCommand(1, EDConfJTab, aArgs, aWords);
	if (r == KErrNone)
		TheJobs.Record(TInt16(aArgs[0]), aArgs[1]);
	return r;
}

static TInt ExecuteCommand(TAudioCommand& aCommand) {
	TUint16* args = aCommand.iArgs;
	switch (aCommand.iOpcode) {
		case EASetAmpG:
			if (args[0] == 0)
				return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_0, args[1]);
			if (args[0] == 1)
				return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_1, args[1]);
			if (args[0] == 4)
				return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_4_5, args[1] | D1094XX_AMPLIFIER_GAIN_4_5_PATH_4_SELECT);
			if (args[0] == 7)
				return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_7_8, args[1] | D1094XX_AMPLIFIER_GAIN_7_8_PATH_7_SELECT);
			return KErrNotSupported;
		case EACtrlPPAm:
			return Pasic::ControlPushPullAmplifier(args[0], args[1], args[2]);
		case EASwitMux:
			return Pasic::SetAudioMux(args[0], args[1]);
		case EASetAdcSR:
		case EASetDacSR:
			if (aCommand.iCount != 1)
				return KErrCorrupt;
			return Pasic::SetSampleRate(aCommand.iOpcode == EASetAdcSR ? EPasicAdc : EPasicDac, args[0]);
		case EAConModeS:
			return Pasic::SetRegister(D1094XX_STEREO_MODE, args[0]);
		case EASetMuxI:
			return Pasic::SetRegister(D1094XX_MUX_INPUT, args[0]);
		case EAMonoCtrl:
			return Pasic::SetRegister(D1094XX_MONO_CONTROL, args[0]);
		case EAStCtrl:
			return Pasic::SetRegister(D1094XX_STEREO_CONTROL, args[0]);
		case EAAdcCtrl:
			return Pasic::SetRegister(D1094XX_ADC_CONTROL, args[0]);
		case EADacCtrl:
			return Pasic::SetRegister(D1094XX_DAC_CONTROL, args[0]);
		case EASetVolt:
			if (args[0] != EPasicMicBias)
				return KErrNotSupported;
			return Pasic::SetVoltage(EPasicMicBias, args[1]);
		case EAI2sRx:
			return Pasic::SetRegister(D1094XX_I2S_RX_CONTROL, args[0]);
		case EDAfeVrx1: {
			TUint16 update[] = { KVrxCtrl1, args[0], args[1] };
			return DspCommand(1, KUpdateAfe, update, 3);
		}
		case EDConfAux:
			return DspCommand(2, KConfAux, args, 7);
		case EDConf2S: {
			static const TUint8 KWords[] = { 11, 11, 20, 20, 20, 16, 16, 25 };
			TInt mode = args[1] & 15;
			if (mode > 7)
				return KErrNotSupported;
			return DspCommand(1, EDConf2S, args, KWords[mode]);
		}
		case EDConfVBSy:
		case EDSetVol:
		case EDSetScal:
		case EDSetMicM:
		case EDConfLib:
			return DspCommand(1, aCommand.iOpcode, args, aCommand.iCount);
		case EDConfJTab:
			return DspConfigureAudioJob(args, aCommand.iCount);
		case EDConfPcmA:
		case EDUser15: {
			TUint channel = aCommand.iOpcode == EDConfPcmA ? 0 : 1;
			if (aCommand.iCount != 4)
				return KErrCorrupt;
			if (!args[2])
				return DspCommand(2, KPcmCommand[channel], args, 4);
			if (args[0] != args[2])
				return KErrCorrupt;
			if (ThePcm[channel].iMidi) {
				if (args[0] != KMidiWords || args[1] != KMidiAddress || args[3] != 0x3e9)
					return KErrCorrupt;
			} else if (!args[0] || args[0] > KDspPcmWords || args[1] != KPcmAddress[channel]) {
				return KErrCorrupt;
			}
			TPcmConfig& config = ThePcm[channel];
			config.iWords = args[0];
			config.iAddress = args[1];
			config.iActive = args[2];
			config.iThreshold = args[3];
			return ConfigurePcm(channel, EFalse);
		}
		case EDUser14:
			return DspCommand(2, 50, args, 2);
		case EWaitMs:
			NKern::Sleep(NKern::TimerTicks(args[0]));
			return KErrNone;
		case EDSetLevels:
			if (aCommand.iCount != 3)
				return KErrCorrupt;
			TheTone.iLevel = args[0];
			// P:E20E mixes the upstream input, which carries a DC offset on the E71 standalone route.
			TheTone.iInput = TheModel == TAudioScript::EE71 && TheRoute == ELocalTone ? 0 : args[1];
			TheTone.iRate = args[2];
			return KErrNone;
		case EExtLsMic:
			return KErrNone;
		default:
			return KErrNotSupported;
	}
}

static void NotifyReady(TDfc*& aWaiter, TBool aReady) {
	if (aWaiter && aReady) {
		aWaiter->DoEnque();
		aWaiter = NULL;
	}
}

void DspDispatchAudio(TAny* /*aPtr*/) {
	TUint status = DSP_COM_STATUS;
	NotifyReady(TheCaptureDfc, status & TheCaptureFlag);
	if (TheMidiDfc)
		NotifyReady(TheMidiDfc, TheUpload ? TheMailbox[0] != TheUpload->iLength : !(status & KDspMidiFlag));
	for (TUint i = 0; i < 2; ++i)
		NotifyReady(ThePlaybackDfc[i], !(status & KPcmFlag[i]));
}

TBool DspRecoverMidiIrq() {
	NKern::Lock();
	DspDispatchAudio(NULL);
	TBool ready = !TheMidiDfc;
	NKern::Unlock();
	return ready;
}

static void ArmNotification(TDfc*& aWaiter, TDfc* aDfc) {
	NKern::Lock();
	aWaiter = aDfc;
	if (aDfc)
		DspDispatchAudio(NULL);
	NKern::Unlock();
}

static TBool IsPcmChannel(TUint aChannel) {
	return aChannel < 2 && ThePcm[aChannel].iOpen && !ThePcm[aChannel].iMidi && TheRoute != ELocalTone;
}

EXPORT_C void Pmb8876Dsp::NotifyPlayback(TUint aChannel, TDfc* aDfc) {
	if (aDfc && !IsPcmChannel(aChannel))
		return;
	if (!aChannel && !aDfc && TheWait)
		TheWait->iGainReady = NULL;
	if (aChannel < 2)
		ArmNotification(ThePlaybackDfc[aChannel], aDfc);
}

TAudioWait::TAudioWait(TDfcQue* aQueue, TAudioOpened aOpened)
	: iDfc(Resume, this, aQueue, 1), iOpened(aOpened), iOpening(EFalse), iVolumeChanged(EFalse),
	iGainPending(EFalse), iGainReady(NULL) {
}

EXPORT_C TBool Pmb8876Dsp::WaitForSpeakerGain(TDfc* aReady) {
	if (!TheWait || !TheWait->iGainPending)
		return EFalse;
	TheWait->iGainReady = aReady;
	return ETrue;
}

void TAudioWait::Cancel() {
	iTimer.Cancel();
	iDfc.Cancel();
	iOpening = EFalse;
	iVolumeChanged = EFalse;
	CompleteGain();
}

void TAudioWait::CompleteGain() {
	iGainPending = EFalse;
	if (iGainReady) {
		iGainReady->Enque();
		iGainReady = NULL;
	}
}

EXPORT_C TInt Pmb8876Dsp::InitAudio(TDfcQue* aQueue, TAudioOpened aOpened) {
	if (!aQueue || !aOpened)
		return KErrArgument;
	if (TheWait)
		return KErrAlreadyExists;
	TheWait = new TAudioWait(aQueue, aOpened);
	if (!TheWait)
		return KErrNoMemory;
	TInt r = InstallMidi(aQueue);
	if (r != KErrNone) {
		delete TheWait;
		TheWait = NULL;
	}
	return r;
}

enum TScriptMode { EFullScript, ERestorePcm, ERestoreWired, EFilterSpeaker, EEqualizedSpeaker };

static TInt ExecuteScript(TAudioScript& script, TAudioScript::TEntry aEntry, TScriptMode aMode = EFullScript) {
	TUint16 slot = aMode == EEqualizedSpeaker ? 0x6200 : 0x6400;
	TBool speaker = aMode == EFilterSpeaker || aMode == EEqualizedSpeaker;
	TInt source = script.iSelectors[TAudioScript::EFormat];
	TBool addPcm = aMode == EFullScript && aEntry == TAudioScript::EAdd && (source == KPcm0 || source == KPcm0 + 1);
	TBool addVoice = addPcm && source == KPcm0 + 1 && script.iSelectors[TAudioScript::ESMVoice] == KFreq8;
	TInt skippedSlots = 0;

	TBool handset = script.iSelectors[TAudioScript::EFormat] == KSrtDsp;
	TInt result = KErrNone;
	for (;;) {
		TAudioCommand command = {};
		TInt r = script.Next(command);
		if (r == KErrEof)
			return speaker ? KErrNotFound : result;
		if (r != KErrNone) {
			Kern::Printf("Audio script %x decode failed %d", aEntry, r);
			return r;
		}
		if (aMode == ERestoreWired && (command.iOpcode != EDConfJTab || (command.iArgs[1] >> 13) != 3))
			continue;
		if (speaker) {
			if (command.iOpcode == EDSetVol)
				return ExecuteCommand(command);
			if (command.iOpcode != EDConfJTab || (command.iArgs[1] >> 13) != 3)
				continue;
			TUint16& selector = command.iArgs[1];
			TUint16 job = selector & 0x7f;
			if (aMode == EFilterSpeaker && (job == 0x59 || job == 0x5a))
				continue;
			selector = slot | (selector & 0xff);
			slot += 0x100;
		}
		// PCM0 owns the speaker filters. Restore only its input and group 3 while PCM1 keeps the DAC running.
		if (aMode == ERestorePcm && command.iOpcode != EDConfPcmA &&
			(TheModel != TAudioScript::EE71 || command.iOpcode != EDSetVol) &&
			(command.iOpcode != EDConfJTab || (command.iArgs[1] & 0xe000) != 0x6000))
			continue;
		if (command.iOpcode == EWaitMs && TheWait && TheRoute != EHandsetSpeech &&
			(aEntry == TAudioScript::EOpen || aEntry == TAudioScript::ESetVolume)) {
			if (&script != &TheWait->iScript)
				TheWait->iScript = script;
			r = TheWait->iTimer.OneShot(NKern::TimerTicks(command.iArgs[0]), TheWait->iDfc);
			if (r != KErrNone)
				return r;
			TheWait->iOpening = aEntry == TAudioScript::EOpen;
			TheWait->iGainPending = TheRoute == ESpeakerPcm;
			return KRequestPending;
		}
		if (TheRoute == EReceiverPcm && TheModel == TAudioScript::EEl71 && aEntry == TAudioScript::EOpen) {
			if (handset) {
				if (command.iOpcode != EDConf2S && command.iOpcode != EDSetVol && command.iOpcode != EDAfeVrx1)
					continue;
			} else if (command.iOpcode == EDConfLib) {
				command.iArgs[10] = 0;
				command.iArgs[12] = KAfeOutput;
			} else if (command.iOpcode == EDConfJTab && (command.iArgs[1] & 0xe0ff) == KSampleRateConverter) {
				command.iArgs[2] = 0;
			} else if (command.iOpcode == EAI2sRx) {
				handset = ETrue;
				script.iSelectors[TAudioScript::EFormat] = KSrtDsp;
				r = script.Start(aEntry);
				if (r != KErrNone)
					return r;
				continue;
			}
		}
		if (TheOutput == EDspLoudspeaker && TheModel == TAudioScript::EE71 && TheRoute == ESpeakerPcm &&
				aEntry == TAudioScript::EOpen && command.iOpcode == EDConfLib) {
			// DSP 0801 P:13CC..13D0 skips group 0, including job 07, for the script's zero input.
			command.iArgs[10] = KToneGroupInput;
		}
		// The add table targets 32 kHz. DSP 0801 P:0B86 selects 6:1 for 8 kHz into a live 48 kHz sink.
		// P:4AA6 must leave room for 320 * 6 words and a 96-word guard in the 2400-word ring.
		if (addVoice && command.iOpcode == EDUser15)
			command.iArgs[3] = 2400 - 320 * 6 - 96;
		if (addVoice && command.iOpcode == EDConfJTab && command.iCount == 3 && (command.iArgs[1] & 0xe07f) == 0xa057)
			command.iArgs[2] = 5;
		if (aEntry == TAudioScript::EAdd && command.iOpcode == EDSetLevels)
			continue;
		if (TheModel == TAudioScript::EE71 && addPcm && command.iOpcode == EDConfJTab) {
			TUint16& selector = command.iArgs[1];
			TInt job = selector & 0x7f;
			// P:E403 applies the shared ECFE gain before the PCM converter.
			if (job == 0x17) {
				skippedSlots += 0x100;
				continue;
			}
			selector -= skippedSlots;
			// The E71 PCM0 add branch assumes an 8 kHz sink. Keep the active speaker clock.
			if (job == 0x05 || job == 0x06) {
				if (job == 0x05 && TheRoute == EMidi)
					selector = (selector & 0xff80) | 0x29;
				command.iArgs[2] = TheRoute == EMidi ? 0xfff9 : 0;
			}
		}
		if (TheModel == TAudioScript::EE71 && TheRoute == ELocalTone && aEntry == TAudioScript::EOpen &&
			command.iOpcode == EDConfJTab && command.iCount == 3 && command.iArgs[1] == 7) {
			// P:E1D0 skips the input gain on a zero level. Install silent oscillators before enabling the output.
			command.iArgs[0] = 9;
			command.iArgs[2] = TheTone.iLevel;
			memclr(command.iArgs + 3, 7 * sizeof(TUint16));
			command.iCount = 10;
		}
		r = ExecuteCommand(command);
		if (r != KErrNone) {
			Kern::Printf("Audio script %x command %x failed %d", aEntry, command.iOpcode, r);
			if (aEntry != TAudioScript::EClose && aEntry != TAudioScript::ERemove)
				return r;
			if (result == KErrNone)
				result = r;
		}
	}
}

static TInt RunScript(TAudioScript::TEntry aEntry, TUint aChannel = 0, TScriptMode aMode = EFullScript) {
	if (TheWait && aEntry == TAudioScript::ESetVolume && TheWait->iOpening) {
		TheWait->iVolumeChanged = ETrue;
		return KErrNone;
	}
	if (TheWait && (aEntry == TAudioScript::ESetVolume || aEntry == TAudioScript::EClose))
		TheWait->Cancel();
	TAudioScript script = TAudioScript();

	if (TheOutput == EDspLoudspeaker) {
		script.iSelectors[TAudioScript::EAction] = KPlaySpk;
	} else {
		script.iSelectors[TAudioScript::EAction] = KPlayWired;
		static const TUint8 KWiredAcc[EDspMediaOutputCount] = { 0, KHsetMono, KHsetSt, KMusicCable };
		script.iSelectors[TAudioScript::EWiredAcc] = KWiredAcc[TheOutput];
	}
	TBool useSrt = TheRoute == ELocalTone || (TheRoute == EReceiverPcm && TheModel == TAudioScript::EEl71 && aEntry == TAudioScript::ESetVolume);
	TBool change = aEntry == TAudioScript::EAdd || aEntry == TAudioScript::ERemove;
	TBool midi = change ? ThePcm[aChannel].iMidi : TheRoute == EMidi;
	script.iSelectors[TAudioScript::EFormat] = useSrt ? KSrtDsp : (midi ? KSse160 : KPcm0) + aChannel;
	TBool handset = TheRoute == EReceiverPcm || TheRoute == EHandsetSpeech;
	if (TheRoute == EHandsetSpeech)
		script.iSelectors[TAudioScript::EFormat] = KCall;
	script.iSelectors[TAudioScript::EMMiOpt] = handset ? KStdHand : KStdHdsfre;
	script.iSelectors[TAudioScript::EVolume] = handset ? TheReceiverVolume : TheMediaVolume[TheOutput];
	if (TheRoute == EMidi && TheMidiVolume >= 0)
		script.iSelectors[TAudioScript::EVolume] = TheMidiVolume;
	TUint8 rate = change && TheRoute == ESpeakerPcm ? ThePcm[aChannel].iRateSelector : TheOutputRate;
	script.iSelectors[TAudioScript::ESMVoice] = midi ? KFreq8 : rate;
	script.iSelectors[TAudioScript::ESampleChn] = TheRoute == ELocalTone || handset ? KMono : KStereo;
	TBool restore = TheRoute == ESpeakerPcm && aEntry == TAudioScript::EAdd && !aChannel && !midi && !ThePcm[1].iMidi;
	if (TheModel == TAudioScript::EE71 && aEntry == TAudioScript::EOpen && aMode == EFullScript) {
		TInt r = script.SelectE71Asp(TheAspActive);
		if (r != KErrNone)
			return r;
	}
	TInt r = script.Start(restore ? TAudioScript::EOpen : aEntry, TheModel);
	if (r != KErrNone)
		return r;
	r = ExecuteScript(script, aEntry, restore ? ERestorePcm : aMode);
	return r == KRequestPending && aEntry == TAudioScript::ESetVolume ? KErrNone : r;
}

static TInt FinishOpen(TInt aResult) {
	TInt words = TheRoute == EReceiverPcm ? KDspReceiverWords : KDspPcmWords;
	if (TheRoute == EMidi)
		words = KMidiWords;
	if (aResult == KErrNone) {
		if (TheRoute == ELocalTone) {
			if (!TheTone.iRate || TheJobs.UpdateSelector(7) < 0)
				aResult = KErrNotSupported;
		} else if (ThePcm[0].iWords != words || ThePcm[0].iActive != words) {
			aResult = KErrNotSupported;
		}
	}
	if (aResult != KErrNone)
		Pmb8876Dsp::ClosePlayback();
	return aResult;
}

void TAudioWait::Resume(TAny* aSelf) {
	TAudioWait& wait = *static_cast<TAudioWait*>(aSelf);
	TInt r = ExecuteScript(wait.iScript, wait.iOpening ? TAudioScript::EOpen : TAudioScript::ESetVolume);
	if (r == KRequestPending)
		return;
	wait.CompleteGain();
	if (!wait.iOpening) {
		if (r != KErrNone)
			Kern::Printf("Delayed volume update failed %d", r);
		return;
	}
	wait.iOpening = EFalse;
	if (r == KErrNone && wait.iVolumeChanged)
		r = RunScript(TAudioScript::ESetVolume);
	TAudioOpened opened = TheRoute == EMidi ? wait.iMidiOpened : wait.iOpened;
	opened(FinishOpen(r));
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackVolume(TInt aSpeaker, TInt aReceiver) {
	if (aSpeaker < 0 || aSpeaker > KMaxVolumeStep || aReceiver < 0 || aReceiver > KMaxVolumeStep)
		return KErrArgument;
	TInt& media = TheMediaVolume[TheRequestedOutput];
	TInt speaker = media;
	TInt receiver = TheReceiverVolume;
	media = aSpeaker;
	TheReceiverVolume = aReceiver;
	TBool handset = TheRoute == EReceiverPcm || TheRoute == EHandsetSpeech;
	if (!ThePlaybackOpen || (handset ? receiver == aReceiver : TheRequestedOutput != TheOutput || speaker == aSpeaker))
		return KErrNone;
	TInt r = RunScript(TAudioScript::ESetVolume);
	if (r != KErrNone) {
		media = speaker;
		TheReceiverVolume = receiver;
		RunScript(TAudioScript::ESetVolume);
	}
	return r;
}

EXPORT_C TInt Pmb8876Dsp::ClosePlayback() {
	return ClosePlayback(0);
}

EXPORT_C TInt Pmb8876Dsp::ClosePlayback(TUint aChannel) {
	if (aChannel >= 2 || !ThePcm[aChannel].iOpen)
		return KErrNotReady;
	if (ThePcm[aChannel].iMidi)
		ArmNotification(TheMidiDfc, NULL);
	NotifyPlayback(aChannel, NULL);
	TPcmConfig& config = ThePcm[aChannel];
	TInt r = config.iStarted ? ConfigurePcm(aChannel, EFalse) : KErrNone;
	DSP_COM_CLEAR = config.iMidi ? KDspMidiFlag : KPcmFlag[aChannel];
	TBool last = !ThePcm[1 - aChannel].iOpen;
	TInt close = RunScript(last ? TAudioScript::EClose : TAudioScript::ERemove, last ? 0 : aChannel);
	if (config.iMidi) {
		TheMidiVolume = -1;
		TheMidiVoiceGain = EFalse;
	}
#ifdef DSP_JTAB_MODULES
	if (config.iEqualizer) {
		TInt release = Equalizer::KModule.SetInstalled(EFalse);
		if (close == KErrNone)
			close = release;
	}
#endif
	config = TPcmConfig();
	if (last) {
		if (TheRoute != EReceiverPcm || TheModel == TAudioScript::EE71)
			ReleasePins();
		ThePlaybackOpen = EFalse;
		Pmb8876Assp::SetClockActive(EClockDsp, TheUpload != NULL);
	}
	return r == KErrNone ? close : r;
}

static TInt SelectAudioModel() {
	TPmb8876DspVersion version;
	TInt r = Pmb8876Dsp::GetVersion(version);
	if (r != KErrNone)
		return r;
	TInt hwid = static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid;
	if (version.iMaskRom != 0x0801 || (hwid != KHwidEl71 && hwid != KHwidE71))
		return KErrNotSupported;
	if (ThePlaybackOpen || TheCaptureFlag || TheUpload)
		return KErrInUse;
	TheModel = hwid == KHwidE71 ? TAudioScript::EE71 : TAudioScript::EEl71;
	return KErrNone;
}

static TInt CaptureScript(TAudioScript::TEntry aEntry, TUint16* aVmParams) {
	TAudioScript script = TAudioScript();
	const TUint8 KRecord = 6;
	const TUint8 KRecordWired = 7;
	const TUint8 KAmr = 2;
	if (TheCaptureInput == EDspInternalMic) {
		script.iSelectors[TAudioScript::EAction] = KRecord;
	} else {
		script.iSelectors[TAudioScript::EAction] = KRecordWired;
		script.iSelectors[TAudioScript::EWiredAcc] = TheCaptureInput == EDspMonoHeadsetMic ? KHsetMono : KHsetSt;
	}
	script.iSelectors[TAudioScript::EFormat] = KAmr;
	script.iSelectors[TAudioScript::EMMiOpt] = KStdHdsfre;
	if (TheModel == TAudioScript::EE71 && aEntry == TAudioScript::EOpen) {
		TInt r = script.SelectE71Asp(TheAspActive);
		if (r != KErrNone)
			return r;
	}
	TInt r = script.Start(aEntry, TheModel);
	if (r != KErrNone)
		return r;

	TBool configured = EFalse;
	TInt result = KErrNone;
	for (;;) {
		TAudioCommand command = {};
		r = script.Next(command);
		if (r == KErrEof)
			return aVmParams && !configured ? KErrCorrupt : result;
		if (r != KErrNone)
			return r;
		if (command.iOpcode == EDSetVmPar) {
			if (!aVmParams || command.iCount != 6)
				return KErrCorrupt;
			memcpy(aVmParams, command.iArgs, 6 * sizeof(TUint16));
			configured = ETrue;
			continue;
		}
		r = ExecuteCommand(command);
		if (r != KErrNone) {
			if (aEntry == TAudioScript::EOpen)
				return r;
			if (result == KErrNone)
				result = r;
		}
	}
}

static TInt StartRecorder(TUint16 aMode, TUint16 aFlag, TDspCaptureInput aInput) {
	if (TUint(aInput) > EDspStereoHeadsetMic)
		return KErrArgument;
	TInt r = SelectAudioModel();
	if (r != KErrNone)
		return r;
	Pmb8876Assp::SetClockActive(EClockDsp, ETrue);
	TheCaptureInput = aInput;
	TheCaptureFlag = aFlag;
	TUint16 start[7] = { aMode };
	r = CaptureScript(TAudioScript::EClose, NULL);
	if (r == KErrNone)
		r = CaptureScript(TAudioScript::EOpen, start + 1);
	if (r == KErrNone) {
		if (aFlag == KPcmCaptureFlag)
			start[1] = KPcmRecordGain;
		DSP_COM_CLEAR = aFlag;
		r = DspCommand(2, KConfAux, start, 7);
	}
	if (r != KErrNone)
		Pmb8876Dsp::CloseCapture();
	return r;
}

EXPORT_C TInt Pmb8876Dsp::OpenCapture() {
	return OpenCapture(EDspInternalMic);
}

EXPORT_C TInt Pmb8876Dsp::OpenCapture(TDspCaptureInput aInput) {
	return StartRecorder(KPcmRecord, KPcmCaptureFlag, aInput);
}

EXPORT_C TInt Pmb8876Dsp::OpenAmrCapture(TDspAmrMode aMode) {
	return OpenAmrCapture(aMode, EDspInternalMic);
}

EXPORT_C TInt Pmb8876Dsp::OpenAmrCapture(TDspAmrMode aMode, TDspCaptureInput aInput) {
	if (TUint(aMode) > EDspAmr1220)
		return KErrArgument;
	const TUint16 KAmrRecord = 0x0100;
	return StartRecorder(KAmrRecord | (aMode << 12), KAmrCaptureFlag, aInput);
}

EXPORT_C TInt Pmb8876Dsp::ReadAmrFrame(TDes8& aFrame) {
	if (TheCaptureFlag != KAmrCaptureFlag || !(DSP_COM_STATUS & KAmrCaptureFlag))
		return KErrNotReady;
	static const TUint8 KBytes[] = { 13, 14, 16, 18, 20, 21, 27, 32, 6 };
	volatile TUint16* words = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + (KAmrAddress - KSharedBase);
	TUint type = (words[0] >> 3) & 15;
	if (type >= sizeof(KBytes) && type != 15) {
		DSP_COM_CLEAR = KAmrCaptureFlag;
		return KErrCorrupt;
	}
	TInt bytes = type == 15 ? 1 : KBytes[type];
	if (aFrame.MaxLength() < bytes)
		return KErrOverflow;
	aFrame.SetLength(bytes);
	for (TInt i = 0; i < bytes; i += 2) {
		TUint16 word = words[i / 2];
		aFrame[i] = word;
		if (i + 1 < bytes)
			aFrame[i + 1] = word >> 8;
	}
	DSP_COM_CLEAR = KAmrCaptureFlag;
	return KErrNone;
}

EXPORT_C void Pmb8876Dsp::NotifyCapture(TDfc* aReady) {
	ArmNotification(TheCaptureDfc, TheCaptureFlag ? aReady : NULL);
}

EXPORT_C TInt Pmb8876Dsp::ReadCapture(TInt16* aSamples, TInt aCapacity) {
	if (!aSamples || aCapacity < KDspCaptureSamples)
		return KErrArgument;
	if (TheCaptureFlag != KPcmCaptureFlag || !(DSP_COM_STATUS & KPcmCaptureFlag))
		return KErrNotReady;
	volatile TUint16* block = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + (KPcmAddress[0] - KSharedBase);
	for (TInt i = 0; i < KDspCaptureSamples; ++i)
		aSamples[i] = TInt16(block[i]);
	DSP_COM_CLEAR = TheCaptureFlag;
	return KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::CloseCapture() {
	if (!TheCaptureFlag)
		return KErrNotReady;
	NotifyCapture(NULL);
	const TUint16 off = 0;
	TInt r = DspCommand(2, KConfAux, &off, 1);
	TInt close = ThePlaybackOpen ? KErrNone : CaptureScript(TAudioScript::EClose, NULL);
	DSP_COM_CLEAR = TheCaptureFlag;
	TheCaptureFlag = 0;
	if (!ThePlaybackOpen)
		Pmb8876Assp::SetClockActive(EClockDsp, EFalse);
	return r == KErrNone ? close : r;
}

EXPORT_C TInt Pmb8876Dsp::SetStereoWidening(TBool aEnabled) {
	TPcmConfig& pcm = ThePcm[0];
	if (!pcm.iOpen || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	if (TheOutput != EDspStereoHeadset || TheRoute != ESpeakerPcm || pcm.iMidi)
		return KErrNotSupported;
	if (pcm.iWidening == aEnabled)
		return KErrNone;
	if (pcm.iPrepared)
		return KErrInUse;
	if (pcm.iStarted) {
		TInt r = CheckPlaybackProcessed(0);
		if (r != KErrNone)
			return r;
	}

	// E71 v45 Audio Script 0x11ac, preset 1 on PCM0.
	const TUint16 code[] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		21, 0, 0, 0, 0,
		0, TUint16((aEnabled ? 7 : 1) << 10),
		(EJTabReset << 9) | 1, 0x6021,
		(EJTabBank << 9) | 1, 1,
		(EDConfJTab << 9) | 2, 0x605b, TUint16(TheOutputRate == KFreq44 ? 44100 : 48000),
		(EDConfJTab << 9) | 1, 0x6002,
		(EDConfJTab << 9) | 4, 0x6053, 1, 0, 1,
		(EDConfJTab << 9) | 1, 0x6002,
		(EDConfJTab << 9) | 2, 0x6006, 0
	};
	TAudioScript script = TAudioScript();
	TInt r = script.Start(TAudioScript::EOpen, code, sizeof(code) / sizeof(TUint16));
	if (r == KErrNone)
		r = ExecuteScript(script, TAudioScript::EOpen);
	if (r == KErrNone && !aEnabled)
		r = RunScript(TAudioScript::EOpen, 0, ERestoreWired);
	if (r == KErrNone)
		pcm.iWidening = aEnabled;
	return r;
}

EXPORT_C void Pmb8876Dsp::SetMediaOutput(TDspMediaOutput aOutput) {
	if (TUint(aOutput) >= EDspMediaOutputCount || TheRequestedOutput == aOutput)
		return;
	InterruptMidi(KErrDisconnected);
	TheRequestedOutput = aOutput;
}

static TInt OpenRoute(TPlaybackRoute aRoute, TUint8 aRate, TInt aVolume = -1) {
	TInt r = SelectAudioModel();
	if (r != KErrNone)
		return r;
	TheMidiVolume = aVolume;
	ThePcm[0].iMidi = aRoute == EMidi;
	TheRoute = aRoute;
	TheOutput = aRoute == EReceiverPcm ? EDspLoudspeaker : TheRequestedOutput;
	TheTone = TToneRoute();
	if (TheRoute != EReceiverPcm || TheModel == TAudioScript::EE71)
		AcquirePins();
	DSP_COM_CLEAR = KPcmFlag[0] | KPcmFlag[1] | KDspMidiFlag;
	TheOutputRate = aRate;
	Pmb8876Assp::SetClockActive(EClockDsp, ETrue);
	ThePlaybackOpen = ETrue;
	ThePcm[0].iRateSelector = aRate;
	ThePcm[0].iOpen = ETrue;
	ThePcm[0].iGainQ15 = 32768;
	r = RunScript(TAudioScript::EOpen);
	return r == KRequestPending ? r : FinishOpen(r);
}

TInt DspSpeakerRateHz() {
	if (!ThePlaybackOpen)
		return 0;
	switch (TheOutputRate) {
		case KFreq44:
			return 44100;
		case KFreq48:
			return 48000;
		default:
			return 0;
	}
}

EXPORT_C TInt Pmb8876Dsp::OpenPlayback() {
	return OpenPlayback(0, 48000);
}

EXPORT_C TBool Pmb8876Dsp::IsMidiChannel(TUint aChannel) {
	return aChannel < 2 && ThePcm[aChannel].iMidi;
}

static TBool CanAddSource() {
	return TheRequestedOutput == TheOutput && (TheRoute == ESpeakerPcm || TheRoute == EMidi) && !(TheWait && TheWait->iOpening);
}

static TInt AddSource(TUint aChannel, TBool aMidi, TInt aRateHz = 0) {
	TPcmConfig& config = ThePcm[aChannel];
	if (!CanAddSource() || config.iOpen || TheUpload)
		return KErrInUse;
	config.iRateSelector = TheOutputRate;
	if (!aMidi && (aChannel || ThePcm[1].iMidi) && TheRoute == ESpeakerPcm) {
		// Select the 32 kHz add table by conversion ratio for the running sink.
		config.iRateSelector = aRateHz == 8000 ? KFreq8 : aRateHz == 22050 ? KFreq16 : KFreq32;
	}
	config.iOpen = ETrue;
	config.iGainQ15 = 32768;
	config.iMidi = aMidi;
	DSP_COM_CLEAR = aMidi ? KDspMidiFlag : KPcmFlag[aChannel];
	TInt r = RunScript(TAudioScript::EAdd, aChannel);
	TInt words = (aRateHz == 22050 || aRateHz == 8000) ? KDspPcmWords / 2 : KDspPcmWords;
	if (r == KErrNone && config.iWords != (aMidi ? KMidiWords : words))
		r = KErrNotSupported;
	if (r == KErrNone && !aMidi && ThePcm[1 - aChannel].iMidi) {
		TInt volume = TheMidiVolume;
		TheMidiVolume = -1;
		if (volume >= 0)
			r = RunScript(TAudioScript::ESetVolume);
		if (r == KErrNone)
			TheMidiVoiceGain = ETrue;
		else
			TheMidiVolume = volume;
	}
	if (r != KErrNone)
		Pmb8876Dsp::ClosePlayback(aChannel);
	return r;
}

EXPORT_C TInt Pmb8876Dsp::OpenPlayback(TUint aChannel, TInt aRateHz) {
	if (aChannel >= 2)
		return KErrArgument;
	if (!ThePlaybackOpen) {
		if (aChannel)
			return KErrNotReady;
		if (aRateHz != 48000 && aRateHz != 44100)
			return KErrNotSupported;
		return OpenRoute(ESpeakerPcm, aRateHz == 44100 ? KFreq44 : KFreq48);
	}
	if (TheOutputRate == KFreq44) {
		if (aRateHz != (aChannel ? 22050 : 44100))
			return KErrInUse;
	} else if (aRateHz != 48000 && !(aChannel && TheRoute == ESpeakerPcm && aRateHz == 8000)) {
		return KErrInUse;
	}
	return AddSource(aChannel, EFalse, aRateHz);
}

EXPORT_C TInt Pmb8876Dsp::OpenStereoOverlay() {
	if (TheRoute != ESpeakerPcm || !ThePcm[0].iStarted || ThePcm[0].iMidi)
		return KErrNotReady;
	// E71 v45 applies speaker filtering and dynamic gain only to PCM0.
	if (TheOutput != EDspLoudspeaker || TheModel != TAudioScript::EEl71 || TheOutputRate != KFreq48)
		return KErrNotSupported;
	TInt r = AddSource(1, EFalse, 48000);
	if (r == KErrNone) {
		// EL71 v45 applies the -10 dB speaker compensation on PCM0 before the mix.
		const TInt KSpeakerTrimQ15 = 10362;
		ThePcm[1].iGainQ15 = KSpeakerTrimQ15;
	}
	return r;
}

EXPORT_C TInt Pmb8876Dsp::OpenHandsetSpeech() {
	if (!TheUpload)
		InterruptMidi(KErrInUse);
	TInt r = SelectAudioModel();
	if (r != KErrNone)
		return r;
	TheRoute = EHandsetSpeech;
	TBool headset = TheRequestedOutput == EDspMonoHeadset || TheRequestedOutput == EDspStereoHeadset;
	TheOutput = headset ? TheRequestedOutput : EDspLoudspeaker;
	TheOutputRate = KFreq8;
	ThePlaybackOpen = ETrue;
	if (TheModel == TAudioScript::EE71)
		AcquirePins();
	Pmb8876Assp::SetClockActive(EClockDsp, ETrue);
	r = RunScript(TAudioScript::EOpen);
	TUint receiveJob = headset ? KSpeechToneJob : 0x4004;
	if (r == KErrNone && (TheJobs.UpdateSelector(0x201c) < 0 || TheJobs.UpdateSelector(receiveJob) < 0))
		r = KErrNotSupported;
	if (r != KErrNone)
		CloseHandsetSpeech();
	return r;
}

EXPORT_C TInt Pmb8876Dsp::OpenSpeechCapture() {
	if (!ThePlaybackOpen || TheRoute != EHandsetSpeech)
		return KErrNotReady;
	if (TheCaptureFlag)
		return KErrInUse;
	const TUint16 start[7] = { KPcmRecord, KPcmRecordGain };
	DSP_COM_CLEAR = KPcmCaptureFlag;
	TInt r = DspCommand(2, KConfAux, start, 7);
	if (r == KErrNone)
		TheCaptureFlag = KPcmCaptureFlag;
	return r;
}

EXPORT_C TInt Pmb8876Dsp::CloseHandsetSpeech() {
	if (!ThePlaybackOpen || TheRoute != EHandsetSpeech)
		return KErrNotReady;
	TInt capture = TheCaptureFlag ? CloseCapture() : KErrNone;
	TInt r = RunScript(TAudioScript::EClose);
	if (TheModel == TAudioScript::EE71)
		ReleasePins();
	ThePlaybackOpen = EFalse;
	Pmb8876Assp::SetClockActive(EClockDsp, EFalse);
	return capture != KErrNone ? capture : r;
}

EXPORT_C TInt Pmb8876Dsp::OpenReceiver() {
	return OpenRoute(EReceiverPcm, KFreq8);
}

#ifdef DSP_JTAB_MODULES
static TInt ConfigureEqualizer(const TInt (&aGainQ12)[5], TDspEqualizerBank aBank, TBool aUpdate) {
	TUint16 code[40] = {};
	TInt pc = TAudioScript::ESetVolume + 1;
	code[TAudioScript::EOpen] = pc;
	code[pc++] = 0;
	code[pc++] = (aUpdate ? 2 : 4) << 10;
	if (!aUpdate) {
		code[pc++] = (EJTabReset << 9) | 1;
		code[pc++] = 0x6021;
	}
	code[pc++] = (EJTabBank << 9) | 1;
	code[pc++] = 1;
	code[pc++] = (EDConfJTab << 9) | (aUpdate ? 0x40 | 7 : 8);
	code[pc++] = 0x6000 | Equalizer::KJob;
	if (!aUpdate)
		code[pc++] = (aBank == EDspEq100Hz ? 2 : 0) | (TheOutputRate == KFreq44);
	TBool enabled = EFalse;
	for (TInt i = 0; i < 5; ++i) {
		code[pc++] = aGainQ12[i] - 4096;
		if (aGainQ12[i] != 4096)
			enabled = ETrue;
	}
	code[pc++] = enabled;
	if (!aUpdate) {
		code[pc++] = (EDConfJTab << 9) | 1;
		code[pc++] = 0x6002;
	}
	TAudioScript script = TAudioScript();
	TInt r = script.Start(TAudioScript::EOpen, code, pc);
	if (r != KErrNone)
		return r;
	return ExecuteScript(script, TAudioScript::EOpen);
}
#endif

static TInt CheckEqHistory() {
	const TPcmConfig& pcm = ThePcm[0];
	if (!pcm.iEqualizer)
		return KErrNotReady;
	if (pcm.iPrepared)
		return KErrInUse;
	return pcm.iStarted ? Pmb8876Dsp::CheckPlaybackProcessed(0) : KErrNone;
}

const TUint16 KBandPass = 0xed80;
const TUint16 KLowPass = 0x5c25;

EXPORT_C TInt Pmb8876Dsp::ReadEqHistory(TDspEqHistory& aState) {
	TInt r = CheckEqHistory();
	if (r == KErrNone)
		r = ReadData(KBandPass, aState.iPass, 10);
	if (r == KErrNone)
		r = ReadData(KLowPass, aState.iLow, 10);
	return r;
}

EXPORT_C TInt Pmb8876Dsp::WriteEqHistory(const TDspEqHistory& aState) {
#ifdef DSP_JTAB_MODULES
	TInt r = CheckEqHistory();
	if (r == KErrNone)
		r = Equalizer::KModule.WriteData(KBandPass, aState.iPass, 10);
	if (r == KErrNone)
		r = Equalizer::KModule.WriteData(KLowPass, aState.iLow, 10);
	return r;
#else
	return KErrNotSupported;
#endif
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackEqualizer(const TInt (&aGainQ12)[5]) {
	return SetPlaybackEqualizer(aGainQ12, EDspEq60Hz);
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackEqualizer(const TInt (&aGainQ12)[5], TDspEqualizerBank aBank) {
#ifdef DSP_JTAB_MODULES
	TPcmConfig& pcm = ThePcm[0];
	if (!pcm.iOpen || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	if (TheOutput != EDspLoudspeaker || TheRoute != ESpeakerPcm || pcm.iMidi || pcm.iFilter)
		return KErrNotSupported;
	for (TInt i = 0; i < 5; ++i)
		if (aGainQ12[i] < 512 || aGainQ12[i] > 16384)
			return KErrArgument;
	if (pcm.iPrepared)
		return KErrInUse;
	if (pcm.iStarted) {
		TInt r = CheckPlaybackProcessed(0);
		if (r != KErrNone)
			return r;
	}
	if (aBank != EDspEq60Hz && aBank != EDspEq100Hz)
		return KErrArgument;
	if (pcm.iEqualizer && pcm.iBank != aBank)
		return KErrInUse;
	if (pcm.iEqualizer)
		return ConfigureEqualizer(aGainQ12, aBank, ETrue);

	TPmb8876DspVersion version;
	TInt r = GetVersion(version);
	if (r != KErrNone)
		return r;
	if (version.iMaskRom != 0x0801 || version.iSubsystem != 0xe101 || ThePcm[1].iOpen)
		return KErrNotSupported;
	for (TInt group = 0; group < 8; ++group) {
		TInt base = group << 13;
		if (TheJobs.UpdateSelector(base | 0x0f) >= 0 || TheJobs.UpdateSelector(base | 0x10) >= 0 ||
				TheJobs.UpdateSelector(base | 0x51) >= 0)
			return KErrNotSupported;
	}
	r = Equalizer::KModule.SetInstalled(ETrue);
	if (r == KErrInUse)
		return KErrNotSupported;
	if (r != KErrNone)
		return r;
	pcm.iEqualizer = ETrue;
	pcm.iBank = aBank;
	r = ConfigureEqualizer(aGainQ12, aBank, EFalse);
	if (r == KErrNone)
		r = RunScript(TAudioScript::EOpen, 0, EEqualizedSpeaker);
	if (r == KErrNone)
		Kern::Printf("DSP equalizer PCM0 %d Hz", DspSpeakerRateHz());
	return r == KErrNotSupported ? KErrCorrupt : r;
#else
	return KErrNotSupported;
#endif
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackFilter(const TInt16 (*aSections)[3][6], TBool aRestoreGain) {
	TPcmConfig& pcm = ThePcm[0];
	if (!pcm.iOpen || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	if (TheOutput != EDspLoudspeaker || TheRoute != ESpeakerPcm || pcm.iMidi || pcm.iEqualizer || (!pcm.iFilter && (pcm.iStarted || ThePcm[1].iOpen)))
		return KErrNotSupported;
	if (pcm.iPrepared)
		return KErrInUse;
	TInt r = KErrNone;
	if (pcm.iStarted) {
		r = CheckPlaybackProcessed(0);
		if (r != KErrNone)
			return r;
	}

	TUint16 job[] = {
		TUint16(pcm.iFilter ? -21 : 21), 0x60d9, 0,
		0x2000, 0, 0, 0, 0, 0x7fff,
		0x2000, 0, 0, 0, 0, 0x7fff,
		0x2000, 0, 0, 0, 0, 0x7fff, 0
	};
	if (aSections)
		memcpy(job + 3, *aSections, sizeof(*aSections));
	else if (aRestoreGain)
		job[3] = 0x1000;
	if (!pcm.iFilter) {
		TUint16 clear[] = { 1, 0x6021 };
		r = DspConfigureAudioJob(clear, 2);
		if (r != KErrNone)
			return r;
	}
	r = DspConfigureAudioJob(job, 22);
	if (r != KErrNone)
		return r;
	if (!pcm.iFilter) {
		job[1] = 0x61da;
		r = DspConfigureAudioJob(job, 22);
		if (r != KErrNone)
			return r;
	}

	if (!pcm.iFilter || pcm.iRestoreGain != aRestoreGain) {
		TInt words = TheModel == TAudioScript::EE71 ? 11 : 6;
		TUint16 selector = TheModel == TAudioScript::EE71 ? 0x628a : 0x628d;
		for (TInt i = 0; i < 2; ++i) {
			TUint16 gain[] = {
				TUint16(pcm.iFilter ? -words : words), selector,
				0, 0, 0, 0, 0x7fff, 0, 0, 0, 0, 0x7fff
			};
			if (aRestoreGain) {
				gain[2] = 0x7fff;
				gain[6] = 0;
			}
			r = DspConfigureAudioJob(gain, words + 1);
			if (r != KErrNone)
				return r;
			selector += 0x101;
		}
	}
	if (!pcm.iFilter) {
		r = RunScript(TAudioScript::EOpen, 0, EFilterSpeaker);
		if (r != KErrNone)
			return r;
		pcm.iFilter = ETrue;
	}
	pcm.iRestoreGain = aRestoreGain;
	return KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackGain(TUint aChannel, TInt aGainQ15) {
	if (aChannel >= 2 || aGainQ15 < 0 || aGainQ15 > 32768)
		return KErrArgument;
	const TPcmConfig& config = ThePcm[aChannel];
	if (!config.iOpen || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	if (config.iMidi || (TheRoute != ESpeakerPcm && TheRoute != EMidi))
		return KErrNotSupported;
	ThePcm[aChannel].iGainQ15 = aGainQ15;
	return KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::OpenTone() {
	return OpenRoute(ELocalTone, KFreq8);
}

EXPORT_C TInt Pmb8876Dsp::SetTone(TInt aFirst, TInt aSecond, TInt aThird) {
	return SetTone(aFirst, aSecond, aThird, 32768);
}

EXPORT_C TInt Pmb8876Dsp::SetTone(TInt aFirst, TInt aSecond, TInt aThird, TInt aGainQ15) {
	if (aGainQ15 < 0 || aGainQ15 > 32768)
		return KErrArgument;
	if (!ThePlaybackOpen || TheRoute == EReceiverPcm || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	TInt selector = TheJobs.UpdateSelector(TheRoute == EHandsetSpeech ? KSpeechToneJob : 7);
	if (selector < 0)
		return selector;
	TUint16 words[10];
	TInt r = TheTone.Encode(selector, aFirst, aSecond, aThird, words);
	if (r != KErrNone)
		return r;
	for (TInt i = 7; i < 10; ++i)
		words[i] = (words[i] * aGainQ15 + 16384) >> 15;
	return DspCommand(1, EDConfJTab, words, 10);
}

EXPORT_C TBool Pmb8876Dsp::PlaybackReady() {
	return PlaybackReady(0);
}

EXPORT_C TBool Pmb8876Dsp::PlaybackReady(TUint aChannel) {
	return IsPcmChannel(aChannel) && !(DSP_COM_STATUS & KPcmFlag[aChannel]);
}

EXPORT_C TInt Pmb8876Dsp::CheckPlaybackProcessed(TUint aChannel) {
	if (aChannel >= 2)
		return KErrArgument;
	const TPcmConfig& config = ThePcm[aChannel];
	if (!config.iStarted || config.iMidi || TheRoute == EReceiverPcm)
		return KErrNotReady;
	if (!PlaybackReady(aChannel))
		return KErrInUse;

	// DSP 0801 releases COM before running group 3 or 5. P:491A and P:49A1 clear the job bits afterwards.
	TUint16 pending;
	TInt r = ReadData(0x7dd2, &pending, 1);
	if (r != KErrNone)
		return r;
	return (pending & (1 << aChannel)) ? KErrInUse : KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::ChangeSecondaryRate(TInt aRateHz) {
	TPcmConfig& pcm = ThePcm[1];
	if (TheRoute != ESpeakerPcm || TheOutputRate != KFreq48 || !ThePcm[0].iOpen || ThePcm[0].iMidi)
		return KErrNotReady;
	if (aRateHz != 8000 && aRateHz != 48000)
		return KErrNotSupported;
	if (pcm.iPrepared)
		return KErrInUse;
	TInt r = CheckPlaybackProcessed(1);
	if (r != KErrNone)
		return r;
	if (pcm.iRateSelector == (aRateHz == 8000 ? KFreq8 : KFreq32))
		return KErrNone;

	if (aRateHz == 48000) {
		// 0801 P:0B84 can leave PCM1 one word past the ring. P:4D99 would
		// enter the unity mixer with zero iterations. Let P:03C2 wrap first.
		TUint16 cursor;
		r = ReadData(0x5218, &cursor, 1);
		if (r != KErrNone)
			return r;
		TUint16 end;
		r = ReadData(0x7dcc, &end, 1);
		if (r != KErrNone)
			return r;
		if (cursor > end) {
			if (cursor != end + 1 || pcm.iWrapping)
				return KErrCorrupt;
			r = WritePlayback(1, NULL, 0);
			if (r != KErrNone)
				return r;
			pcm.iWrapping = ETrue;
			return KRequestPending;
		}
	}

	TInt gain = pcm.iGainQ15;
	r = ClosePlayback(1);
	if (r != KErrNone)
		return r;
	r = OpenPlayback(1, aRateHz);
	if (r == KErrNone)
		pcm.iGainQ15 = gain;
	return r;
}

EXPORT_C TInt Pmb8876Dsp::WritePlayback(const TUint16* aSamples, TInt aWords) {
	return WritePlayback(0, aSamples, aWords);
}

EXPORT_C TInt Pmb8876Dsp::WritePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords) {
	TInt r = PreparePlayback(aChannel, aSamples, aWords);
	if (r != KErrNone)
		return r;
	return PublishPlayback(aChannel);
}

EXPORT_C TInt Pmb8876Dsp::PreparePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords) {
	if (!IsPcmChannel(aChannel))
		return KErrNotReady;
	TPcmConfig& config = ThePcm[aChannel];
	if (aWords < 0 || aWords > config.iWords || (TheRoute != EReceiverPcm && (aWords & 1)) || (aWords && !aSamples))
		return KErrArgument;
	if (TheWait && TheWait->iOpening) {
		if (TheRoute != ESpeakerPcm || aChannel || config.iWords != KDspPcmWords || config.iActive != config.iWords)
			return KErrNotReady;
		for (TInt i = 0; i < aWords; ++i)
			if (aSamples[i])
				return KErrNotReady;
	}
	if (config.iPrepared || !PlaybackReady(aChannel))
		return KErrInUse;
	volatile TUint16* pcm = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + (config.iAddress - KSharedBase);
	TInt i = 0;
	TInt gain = config.iGainQ15;
	if (TheRoute == EReceiverPcm && TheModel == TAudioScript::EEl71)
		gain = (TheReceiverVolume << 15) / KMaxVolumeStep;
	if (TheOutput == EDspMonoHeadset) {
		for (; i < aWords; i += 2) {
			TInt sum = TInt16(aSamples[i]) + TInt16(aSamples[i + 1]);
			TInt sample = ((sum / 2) * gain) >> 15;
			pcm[i] = sample;
			pcm[i + 1] = sample;
		}
	} else if (gain != 32768) {
		for (; i < aWords; ++i)
			pcm[i] = (TInt16(aSamples[i]) * gain) >> 15;
	} else {
		for (; i < aWords; ++i)
			pcm[i] = aSamples[i];
	}
	for (; i < config.iWords; ++i)
		pcm[i] = 0;
	config.iPrepared = ETrue;
	return KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::PublishPlayback(TUint aChannel) {
	if (aChannel >= 2 || !ThePcm[aChannel].iPrepared)
		return KErrNotReady;
	TPcmConfig& config = ThePcm[aChannel];
	config.iPrepared = EFalse;
	DSP_COM_SET = KPcmFlag[aChannel];
	if (config.iStarted)
		return KErrNone;
	TInt r = ConfigurePcm(aChannel, ETrue);
	if (r == KErrNone)
		config.iStarted = ETrue;
	else
		DSP_COM_CLEAR = KPcmFlag[aChannel];
	return r;
}

TInt DspRestartAudio() {
	if (ThePlaybackOpen || TheCaptureFlag || TheUpload)
		return KErrInUse;
	TInt r = DspRestart();
	TheBankState = r == KErrNone ? EBankEmpty : EBankFailed;
	return r;
}

TMidiUpload::TMidiUpload(TDfcQue* aQueue, TAudioOpened aComplete)
	: iDfc(Advance, this, aQueue, 1), iComplete(aComplete), iOffset(0) {
}

TInt TMidiUpload::Submit() {
	TInt count = Min(255, KBankWords - iOffset);
	iLength = count | (iOffset ? 0 : 0x8000);
	for (TInt i = 0; i < count; ++i)
		TheMailbox[i + 1] = KMidiBank[iOffset + i];
	TheMailbox[0] = iLength;
	TInt r = iTimer.OneShot(NKern::TimerTicks(KMidiTimeoutMs), iDfc);
	if (r != KErrNone)
		return r;
	ArmNotification(TheMidiDfc, &iDfc);
	r = DspCommand(iOffset ? 1 : 2, KMidiUpload, NULL, 0);
	if (r != KErrNone) {
		ArmNotification(TheMidiDfc, NULL);
		iTimer.Cancel();
		iDfc.Cancel();
		return r;
	}
	iOffset += count;
	return KRequestPending;
}

void TMidiUpload::Advance(TAny* aSelf) {
	TMidiUpload* upload = static_cast<TMidiUpload*>(aSelf);
	ArmNotification(TheMidiDfc, NULL);
	upload->iTimer.Cancel();
	upload->iDfc.Cancel();
	TUint16 status = TheMailbox[0];
	TInt r = KErrNone;
	if (status != KMidiReady) {
		Kern::Printf("DSP MIDI bank offset %d status %04x", upload->iOffset, status);
		r = status == upload->iLength ? KErrTimedOut : KErrCorrupt;
	} else if (upload->iOffset < KBankWords) {
		r = upload->Submit();
		if (r == KRequestPending)
			return;
	} else {
		TheBankState = EBankLoaded;
	}
	if (r != KErrNone)
		TheBankState = EBankFailed;
	TAudioOpened complete = upload->iComplete;
	TheUpload = NULL;
	Pmb8876Assp::SetClockActive(EClockDsp, ThePlaybackOpen);
	delete upload;
	complete(r);
}

EXPORT_C TInt Pmb8876Dsp::LoadMidiBank(TDfcQue* aQueue, TAudioOpened aComplete) {
	if (!aQueue || !aComplete)
		return KErrArgument;
	if (TheCaptureFlag || TheUpload || ThePcm[0].iMidi || ThePcm[1].iMidi || (ThePcm[0].iOpen && ThePcm[1].iOpen))
		return KErrInUse;
	if (ThePlaybackOpen && !CanAddSource())
		return KErrInUse;
	if (TheBankState == EBankLoaded)
		return KErrNone;
	if (TheBankState == EBankFailed) {
		TInt r = DspRestartAudio();
		if (r != KErrNone)
			return r;
	}
	TPmb8876DspVersion version;
	TInt r = GetVersion(version);
	if (r != KErrNone)
		return r;
	if (version.iMaskRom != 0x0801)
		return KErrNotSupported;
	TheUpload = new TMidiUpload(aQueue, aComplete);
	if (!TheUpload)
		return KErrNoMemory;
	Pmb8876Assp::SetClockActive(EClockDsp, ETrue);
	r = TheUpload->Submit();
	if (r != KRequestPending) {
		TheBankState = EBankFailed;
		delete TheUpload;
		TheUpload = NULL;
		Pmb8876Assp::SetClockActive(EClockDsp, ThePlaybackOpen);
	}
	return r;
}

EXPORT_C TInt Pmb8876Dsp::OpenMidi(TAudioOpened aOpened) {
	return DspOpenMidi(aOpened, -1);
}

TInt DspSetMidiVolume(TInt aVolume) {
	if (TheMidiVoiceGain || aVolume == TheMidiVolume)
		return KErrNone;
	TInt previous = TheMidiVolume;
	TheMidiVolume = aVolume;
	TInt r = RunScript(TAudioScript::ESetVolume);
	if (r != KErrNone) {
		TheMidiVolume = previous;
		RunScript(TAudioScript::ESetVolume);
	}
	return r;
}

TInt DspOpenMidi(void (*aOpened)(TInt), TInt aVolume) {
	if (!aOpened)
		return KErrArgument;
	if (!TheWait || TheBankState != EBankLoaded)
		return KErrNotReady;
	if (ThePlaybackOpen) {
		if (ThePcm[0].iMidi || ThePcm[1].iMidi)
			return KErrInUse;
		TInt r = AddSource(ThePcm[0].iOpen ? 1 : 0, ETrue);
		if (r == KErrNone)
			TheMidiVoiceGain = ETrue;
		return r;
	}
	TInt r = OpenRoute(EMidi, KFreq48, aVolume);
	if (r == KRequestPending)
		TheWait->iMidiOpened = aOpened;
	return r;
}

EXPORT_C TInt Pmb8876Dsp::WriteMidi(const TUint16* aFrame, TDfc* aReady) {
	if (!aFrame)
		return KErrArgument;
	TUint channel = ThePcm[1].iMidi ? 1 : 0;
	if (!ThePcm[channel].iMidi || TheWait->iOpening)
		return KErrNotReady;
	if (DSP_COM_STATUS & KDspMidiFlag)
		return KErrInUse;
	for (TInt i = 0; i < KDspMidiFrameWords; ++i)
		TheMailbox[i] = aFrame[i];
	DSP_COM_SET = KDspMidiFlag;
	TPcmConfig& config = ThePcm[channel];
	if (!config.iStarted) {
		TInt r = ConfigurePcm(channel, ETrue);
		if (r != KErrNone)
			return r;
		config.iStarted = ETrue;
	}
	ArmNotification(TheMidiDfc, aReady);
	return KErrNone;
}

TBool DspMidiVoiceGain() {
	return TheMidiVoiceGain;
}

TInt DspMidiRateHz() {
	return TheRoute == EMidi ? 32000 : DspSpeakerRateHz();
}
