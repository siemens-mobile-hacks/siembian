#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>
#include <pasic.h>
#include <D1094XX.h>
#include "audio_script.h"

static const TUint16 KPcmFlag[] = { 1 << 8, 1 << 7 };
static const TUint16 KPcmCommand[] = { 45, 49 };
static const TUint16 KPcmAddress[] = { 0xd6db, 0xd95b };
const TUint16 KSharedBase = 0xd000;
const TUint16 KIdle = 14;
const TUint8 KPlaySpk = 0;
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
const TUint8 KStereo = 1;

struct TPcmConfig {
	TUint16 iWords;
	TUint16 iAddress;
	TUint16 iActive;
	TUint16 iThreshold;
	TInt iGainQ15;
	TUint8 iRateSelector;
	TBool iPrepared;
	TBool iStarted;
	TBool iOpen;
};

class TAudioWait {
public:
	TAudioWait(TDfcQue* aQueue, TAudioOpened aOpened);
	static void Resume(TAny* aSelf);
	void Cancel();
	NTimer iTimer;
	TDfc iDfc;
	TAudioScript iScript;
	TAudioOpened iOpened;
	TBool iOpening;
	TBool iVolumeChanged;
};

static TAudioWait* TheWait;
static TDfc* ThePlaybackDfc[2];
static TAudioJobs TheJobs;
static TPcmConfig ThePcm[2];
static TUint8 TheOutputRate;
static TBool ThePlaybackOpen;
enum TPlaybackRoute { ESpeakerPcm, EReceiverPcm, ELocalTone };
static TPlaybackRoute TheRoute;
static TToneRoute TheTone;
static TInt TheSpeakerVolume;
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
	TInt r = DspCommand(1, EDConfJTab, aArgs, aWords);
	if (r == KErrNone)
		TheJobs.Record(TInt16(aArgs[0]), aArgs[1]);
	return r;
}

static TInt ExecuteCommand(TAudioCommand& aCommand) {
	TUint16* args = aCommand.iArgs;
	switch (aCommand.iOpcode) {
		case EASetAmpG:
			if (args[0] == 4)
				return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_4_5, args[1] | D1094XX_AMPLIFIER_GAIN_4_5_PATH_4_SELECT);
			if (args[0] == 7)
				return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_7_8, args[1] | D1094XX_AMPLIFIER_GAIN_7_8_PATH_7_SELECT);
			return KErrNotSupported;
		case EACtrlPPAm:
			return Pasic::ControlPushPullAmplifier(args[0], args[1], args[2]);
		case EASwitMux:
			return Pasic::SetAudioMux(args[0], args[1]);
		case EASetDacSR: {
			TUint8 rate = Pasic::Register(D1094XX_SAMPLE_RATE) & ~D1094XX_SAMPLE_RATE_DAC;
			return Pasic::SetRegister(D1094XX_SAMPLE_RATE, rate | (args[0] << D1094XX_SAMPLE_RATE_DAC_SHIFT));
		}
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
			if (args[0] != EPasicVlpreg)
				return KErrNotSupported;
			return Pasic::SetVoltage(EPasicVlpreg, args[1]);
		case EAI2sRx:
			return Pasic::SetRegister(D1094XX_I2S_RX_CONTROL, args[0]);
		case EDAfeVrx1: {
			TUint16 update[] = { KVrxCtrl1, args[0], args[1] };
			return DspCommand(1, KUpdateAfe, update, 3);
		}
		case EDConfAux:
			return DspCommand(2, 25, args, 7);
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
			if (args[0] > KDspPcmWords || args[1] != KPcmAddress[channel])
				return KErrCorrupt;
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
			TheTone.iInput = args[1];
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
	for (TUint i = 0; i < 2; ++i)
		NotifyReady(ThePlaybackDfc[i], !(status & KPcmFlag[i]));
}

EXPORT_C void Pmb8876Dsp::NotifyPlayback(TUint aChannel, TDfc* aDfc) {
	if (aChannel >= 2)
		return;
	NKern::Lock();
	ThePlaybackDfc[aChannel] = aDfc;
	if (aDfc)
		DspDispatchAudio(NULL);
	NKern::Unlock();
}

TAudioWait::TAudioWait(TDfcQue* aQueue, TAudioOpened aOpened)
	: iDfc(Resume, this, aQueue, 1), iOpened(aOpened), iOpening(EFalse), iVolumeChanged(EFalse) {
}

void TAudioWait::Cancel() {
	iTimer.Cancel();
	iDfc.Cancel();
	iOpening = EFalse;
	iVolumeChanged = EFalse;
}

EXPORT_C TInt Pmb8876Dsp::InitAudio(TDfcQue* aQueue, TAudioOpened aOpened) {
	if (!aQueue || !aOpened)
		return KErrArgument;
	if (TheWait)
		return KErrAlreadyExists;
	TheWait = new TAudioWait(aQueue, aOpened);
	if (!TheWait)
		return KErrNoMemory;
	return KErrNone;
}

static TInt ExecuteScript(TAudioScript& script, TAudioScript::TEntry aEntry, TBool aRestorePcm0 = EFalse) {
	TBool voice = aEntry == TAudioScript::EAdd && script.iSelectors[TAudioScript::ESMVoice] == KFreq8;
	TBool handset = script.iSelectors[TAudioScript::EFormat] == KSrtDsp;
	TInt result = KErrNone;
	for (;;) {
		TAudioCommand command = {};
		TInt r = script.Next(command);
		if (r == KErrEof)
			return result;
		if (r != KErrNone) {
			Kern::Printf("Audio script %x decode failed %d", aEntry, r);
			return r;
		}
		// PCM0 owns the speaker filters. Restore only its input and group 3 while PCM1 keeps the DAC running.
		if (aRestorePcm0 && command.iOpcode != EDConfPcmA &&
			(command.iOpcode != EDConfJTab || (command.iArgs[1] & 0xe000) != 0x6000))
			continue;
		if (command.iOpcode == EWaitMs && TheWait &&
			(aEntry == TAudioScript::EOpen || aEntry == TAudioScript::ESetVolume)) {
			if (&script != &TheWait->iScript)
				TheWait->iScript = script;
			r = TheWait->iTimer.OneShot(NKern::TimerTicks(command.iArgs[0]), TheWait->iDfc);
			if (r != KErrNone)
				return r;
			TheWait->iOpening = aEntry == TAudioScript::EOpen;
			return KRequestPending;
		}
		if (TheRoute == EReceiverPcm && aEntry == TAudioScript::EOpen) {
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
		// The add table targets 32 kHz. DSP 0801 P:0B86 selects 6:1 for 8 kHz into a live 48 kHz sink.
		// P:4AA6 must leave room for 320 * 6 words and a 96-word guard in the 2400-word ring.
		if (voice && command.iOpcode == EDUser15)
			command.iArgs[3] = 2400 - 320 * 6 - 96;
		if (voice && command.iOpcode == EDConfJTab && command.iCount == 3 && (command.iArgs[1] & 0xe07f) == 0xa057)
			command.iArgs[2] = 5;
		if (aEntry == TAudioScript::EAdd && command.iOpcode == EDSetLevels)
			continue;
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

static TInt RunScript(TAudioScript::TEntry aEntry, TUint aChannel = 0) {
	if (TheWait && aEntry == TAudioScript::ESetVolume && TheWait->iOpening) {
		TheWait->iVolumeChanged = ETrue;
		return KErrNone;
	}
	if (TheWait && (aEntry == TAudioScript::ESetVolume || aEntry == TAudioScript::EClose))
		TheWait->Cancel();
	TAudioScript script = TAudioScript();

	script.iSelectors[TAudioScript::EAction] = KPlaySpk;
	TBool useSrt = TheRoute == ELocalTone || (TheRoute == EReceiverPcm && aEntry == TAudioScript::ESetVolume);
	script.iSelectors[TAudioScript::EFormat] = useSrt ? KSrtDsp : KPcm0 + aChannel;
	script.iSelectors[TAudioScript::EMMiOpt] = TheRoute == EReceiverPcm ? KStdHand : KStdHdsfre;
	script.iSelectors[TAudioScript::EVolume] = TheRoute == EReceiverPcm ? TheReceiverVolume : TheSpeakerVolume;
	script.iSelectors[TAudioScript::ESMVoice] = aChannel ? ThePcm[1].iRateSelector : TheOutputRate;
	script.iSelectors[TAudioScript::ESampleChn] = TheRoute == ESpeakerPcm ? KStereo : KMono;
	TBool restore = aEntry == TAudioScript::EAdd && !aChannel;
	TInt r = script.Start(restore ? TAudioScript::EOpen : aEntry);
	if (r != KErrNone)
		return r;
	r = ExecuteScript(script, aEntry, restore);
	return r == KRequestPending && aEntry == TAudioScript::ESetVolume ? KErrNone : r;
}

static TInt FinishOpen(TInt aResult) {
	TInt words = TheRoute == EReceiverPcm ? KDspReceiverWords : KDspPcmWords;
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
	if (!wait.iOpening) {
		if (r != KErrNone)
			Kern::Printf("Delayed volume update failed %d", r);
		return;
	}
	wait.iOpening = EFalse;
	if (r == KErrNone && wait.iVolumeChanged)
		r = RunScript(TAudioScript::ESetVolume);
	wait.iOpened(FinishOpen(r));
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackVolume(TInt aSpeaker, TInt aReceiver) {
	if (aSpeaker < 0 || aSpeaker > KMaxVolumeStep || aReceiver < 0 || aReceiver > KMaxVolumeStep)
		return KErrArgument;
	TInt speaker = TheSpeakerVolume;
	TInt receiver = TheReceiverVolume;
	TheSpeakerVolume = aSpeaker;
	TheReceiverVolume = aReceiver;
	if (!ThePlaybackOpen || (TheRoute == EReceiverPcm ? receiver == aReceiver : speaker == aSpeaker))
		return KErrNone;
	TInt r = RunScript(TAudioScript::ESetVolume);
	if (r != KErrNone) {
		TheSpeakerVolume = speaker;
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
	NotifyPlayback(aChannel, NULL);
	TPcmConfig& config = ThePcm[aChannel];
	TInt r = config.iStarted ? ConfigurePcm(aChannel, EFalse) : KErrNone;
	DSP_COM_CLEAR = KPcmFlag[aChannel];
	TBool last = !ThePcm[1 - aChannel].iOpen;
	TInt close = RunScript(last ? TAudioScript::EClose : TAudioScript::ERemove, last ? 0 : aChannel);
	config = TPcmConfig();
	if (last) {
		if (TheRoute != EReceiverPcm)
			ReleasePins();
		ThePlaybackOpen = EFalse;
	}
	return r == KErrNone ? close : r;
}

static TInt OpenRoute(TPlaybackRoute aRoute, TUint8 aRate) {
	TPmb8876DspVersion version;
	TInt r = Pmb8876Dsp::GetVersion(version);
	if (r != KErrNone)
		return r;
	if (version.iMaskRom != 0x0801 || static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid != KHwidEl71)
		return KErrNotSupported;
	if (ThePlaybackOpen)
		return KErrInUse;
	r = DspCommand(0, KIdle, NULL, 0);
	if (r != KErrNone)
		return r;
	TheRoute = aRoute;
	TheTone = TToneRoute();
	if (TheRoute != EReceiverPcm)
		AcquirePins();
	DSP_COM_CLEAR = KPcmFlag[0] | KPcmFlag[1];
	ThePlaybackOpen = ETrue;
	TheOutputRate = aRate;
	ThePcm[0].iOpen = ETrue;
	ThePcm[0].iGainQ15 = 32768;
	r = RunScript(TAudioScript::EOpen);
	return r == KRequestPending ? r : FinishOpen(r);
}

EXPORT_C TInt Pmb8876Dsp::OpenPlayback() {
	return OpenPlayback(0, 48000);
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
	TPcmConfig& config = ThePcm[aChannel];
	if (TheRoute != ESpeakerPcm || config.iOpen || (TheWait && TheWait->iOpening))
		return KErrInUse;
	if (TheOutputRate == KFreq44) {
		if (aRateHz != (aChannel ? 22050 : 44100))
			return KErrInUse;
	} else if (aRateHz != 48000 && !(aChannel && aRateHz == 8000)) {
		return KErrInUse;
	}
	// Select the 32 kHz add table by conversion ratio for the running sink.
	if (aChannel) {
		if (aRateHz == 8000)
			config.iRateSelector = KFreq8;
		else
			config.iRateSelector = aRateHz == 22050 ? KFreq16 : KFreq32;
	}
	config.iOpen = ETrue;
	config.iGainQ15 = 32768;
	DSP_COM_CLEAR = KPcmFlag[aChannel];
	TInt r = RunScript(TAudioScript::EAdd, aChannel);
	TInt words = aRateHz < 44100 ? KDspPcmWords / 2 : KDspPcmWords;
	if (r == KErrNone && config.iWords != words)
		r = KErrNotSupported;
	if (r != KErrNone)
		ClosePlayback(aChannel);
	return r;
}

EXPORT_C TInt Pmb8876Dsp::OpenReceiver() {
	return OpenRoute(EReceiverPcm, KFreq8);
}

EXPORT_C TInt Pmb8876Dsp::SetPlaybackGain(TUint aChannel, TInt aGainQ15) {
	if (aChannel >= 2 || aGainQ15 < 0 || aGainQ15 > 32768)
		return KErrArgument;
	const TPcmConfig& config = ThePcm[aChannel];
	if (!config.iOpen || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	if (TheRoute != ESpeakerPcm)
		return KErrNotSupported;
	ThePcm[aChannel].iGainQ15 = aGainQ15;
	return KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::OpenTone() {
	return OpenRoute(ELocalTone, KFreq8);
}

EXPORT_C TInt Pmb8876Dsp::SetTone(TInt aFirst, TInt aSecond, TInt aThird) {
	if (!ThePlaybackOpen || TheRoute == EReceiverPcm || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	TInt selector = TheJobs.UpdateSelector(7);
	if (selector < 0)
		return selector;
	TUint16 words[10];
	TInt r = TheTone.Encode(selector, aFirst, aSecond, aThird, words);
	if (r != KErrNone)
		return r;
	return DspCommand(1, EDConfJTab, words, 10);
}

EXPORT_C TBool Pmb8876Dsp::PlaybackReady() {
	return PlaybackReady(0);
}

EXPORT_C TBool Pmb8876Dsp::PlaybackReady(TUint aChannel) {
	return aChannel < 2 && !(DSP_COM_STATUS & KPcmFlag[aChannel]);
}

EXPORT_C TInt Pmb8876Dsp::CheckPlaybackProcessed(TUint aChannel) {
	if (aChannel >= 2)
		return KErrArgument;
	const TPcmConfig& config = ThePcm[aChannel];
	if (!config.iStarted || TheRoute == EReceiverPcm)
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
	if (aChannel >= 2 || !ThePcm[aChannel].iOpen || TheRoute == ELocalTone || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	TPcmConfig& config = ThePcm[aChannel];
	if (aWords < 0 || aWords > config.iWords || (TheRoute != EReceiverPcm && (aWords & 1)) || (aWords && !aSamples))
		return KErrArgument;
	if (config.iPrepared || !PlaybackReady(aChannel))
		return KErrInUse;
	volatile TUint16* pcm = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + (config.iAddress - KSharedBase);
	TInt i = 0;
	TInt gain = TheRoute == EReceiverPcm ? (TheReceiverVolume << 15) / KMaxVolumeStep : config.iGainQ15;
	if (gain != 32768) {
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
