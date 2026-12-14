#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>
#include <pasic.h>
#include <D1094XX.h>
#include "audio_script.h"

const TUint16 KPcmFlag = 1 << 8;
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
const TUint8 KFreq48 = 8;
const TUint8 KStereo = 1;

struct TPcmConfig {
	TUint16 iWords;
	TUint16 iAddress;
	TUint16 iActive;
	TBool iPrepared;
	TUint16 iMode;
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
static TDfc* ThePlaybackDfc;
static TAudioJobs TheJobs;
static TPcmConfig ThePcm;
static TBool ThePcmStarted;
static TBool ThePlaybackOpen;
static TBool TheReceiver;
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

static TInt ConfigurePcm(TBool aActive) {
	TUint16 params[] = { ThePcm.iWords, ThePcm.iAddress, TUint16(aActive ? ThePcm.iActive : 0), ThePcm.iMode };
	return DspCommand(2, EDConfPcmA, params, 4);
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
			if (args[0] == 0 || args[0] > 0x500 || args[1] < KSharedBase + 0x600 ||
					args[1] + args[0] > KSharedBase + DSP_RAM_SIZE / sizeof(TUint16))
				return KErrCorrupt;
			ThePcm.iWords = args[0];
			ThePcm.iAddress = args[1];
			ThePcm.iActive = args[2];
			ThePcm.iMode = args[3];
			return ConfigurePcm(EFalse);
		case EDUser14:
			return DspCommand(2, 50, args, 2);
		case EDUser15:
			args[2] = 0;
			return DspCommand(2, 49, args, 4);
		case EWaitMs:
			NKern::Sleep(NKern::TimerTicks(args[0]));
			return KErrNone;
		case EDSetLevels:
		case EExtLsMic:
			return KErrNone;
		default:
			return KErrNotSupported;
	}
}

void DspDispatchAudio(TAny* /*aPtr*/) {
	if (ThePlaybackDfc && Pmb8876Dsp::PlaybackReady()) {
		ThePlaybackDfc->DoEnque();
		ThePlaybackDfc = NULL;
	}
}

EXPORT_C void Pmb8876Dsp::NotifyPlayback(TUint aChannel, TDfc* aDfc) {
	if (aChannel)
		return;
	NKern::Lock();
	ThePlaybackDfc = aDfc;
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

static TInt ExecuteScript(TAudioScript& script, TAudioScript::TEntry aEntry) {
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
		if (TheReceiver && aEntry == TAudioScript::EOpen) {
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
		r = ExecuteCommand(command);
		if (r != KErrNone) {
			Kern::Printf("Audio script %x command %x failed %d", aEntry, command.iOpcode, r);
			if (aEntry != TAudioScript::EClose)
				return r;
			if (result == KErrNone)
				result = r;
		}
	}
}

static TInt RunScript(TAudioScript::TEntry aEntry) {
	if (TheWait && aEntry == TAudioScript::ESetVolume && TheWait->iOpening) {
		TheWait->iVolumeChanged = ETrue;
		return KErrNone;
	}
	if (TheWait && (aEntry == TAudioScript::ESetVolume || aEntry == TAudioScript::EClose))
		TheWait->Cancel();
	TAudioScript script = TAudioScript();

	script.iSelectors[TAudioScript::EAction] = KPlaySpk;
	TBool handset = TheReceiver && aEntry == TAudioScript::ESetVolume;
	script.iSelectors[TAudioScript::EFormat] = handset ? KSrtDsp : KPcm0;
	script.iSelectors[TAudioScript::EMMiOpt] = TheReceiver ? KStdHand : KStdHdsfre;
	script.iSelectors[TAudioScript::EVolume] = TheReceiver ? TheReceiverVolume : TheSpeakerVolume;
	script.iSelectors[TAudioScript::ESMVoice] = TheReceiver ? KFreq8 : KFreq48;
	script.iSelectors[TAudioScript::ESampleChn] = TheReceiver ? KMono : KStereo;
	TInt r = script.Start(aEntry);
	if (r != KErrNone)
		return r;
	r = ExecuteScript(script, aEntry);
	return r == KRequestPending && aEntry == TAudioScript::ESetVolume ? KErrNone : r;
}

static TInt FinishOpen(TInt aResult) {
	TInt words = TheReceiver ? KDspReceiverWords : KDspPcmWords;
	if (aResult == KErrNone && (ThePcm.iWords != words || ThePcm.iActive != words))
		aResult = KErrNotSupported;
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
	if (!ThePlaybackOpen || (TheReceiver ? receiver == aReceiver : speaker == aSpeaker))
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
	if (!ThePlaybackOpen)
		return KErrNotReady;
	TInt r = KErrNone;
	NotifyPlayback(0, NULL);
	if (ThePcmStarted)
		r = ConfigurePcm(EFalse);
	ThePcmStarted = EFalse;
	DSP_COM_CLEAR = KPcmFlag;
	TInt close = RunScript(TAudioScript::EClose);
	if (!TheReceiver)
		ReleasePins();
	ThePlaybackOpen = EFalse;
	return r == KErrNone ? close : r;
}

static TInt OpenPcm(TBool aReceiver) {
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
	TheReceiver = aReceiver;
	if (!TheReceiver)
		AcquirePins();
	DSP_COM_CLEAR = KPcmFlag;
	r = RunScript(TAudioScript::EClose);
	if (r != KErrNone) {
		if (!TheReceiver)
			ReleasePins();
		return r;
	}
	ThePlaybackOpen = ETrue;
	ThePcm = TPcmConfig();
	r = RunScript(TAudioScript::EOpen);
	return r == KRequestPending ? r : FinishOpen(r);
}

EXPORT_C TInt Pmb8876Dsp::OpenPlayback() {
	return OpenPcm(EFalse);
}

EXPORT_C TInt Pmb8876Dsp::OpenReceiver() {
	return OpenPcm(ETrue);
}

EXPORT_C TBool Pmb8876Dsp::PlaybackReady() {
	return !(DSP_COM_STATUS & KPcmFlag);
}

EXPORT_C TInt Pmb8876Dsp::WritePlayback(const TUint16* aSamples, TInt aWords) {
	TInt r = PreparePlayback(0, aSamples, aWords);
	if (r != KErrNone)
		return r;
	return PublishPlayback(0);
}

EXPORT_C TInt Pmb8876Dsp::PreparePlayback(TUint aChannel, const TUint16* aSamples, TInt aWords) {
	if (aChannel || !ThePlaybackOpen || (TheWait && TheWait->iOpening))
		return KErrNotReady;
	if (aWords < 0 || aWords > ThePcm.iWords || (!TheReceiver && (aWords & 1)) || (aWords && !aSamples))
		return KErrArgument;
	if (ThePcm.iPrepared || !PlaybackReady())
		return KErrInUse;
	volatile TUint16* pcm = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + (ThePcm.iAddress - KSharedBase);
	TInt i = 0;
	if (TheReceiver) {
		TInt gain = (TheReceiverVolume << 15) / KMaxVolumeStep;
		for (; i < aWords; ++i)
			pcm[i] = (TInt16(aSamples[i]) * gain) >> 15;
	} else {
		for (; i < aWords; ++i)
			pcm[i] = aSamples[i];
	}
	for (; i < ThePcm.iWords; ++i)
		pcm[i] = 0;
	ThePcm.iPrepared = ETrue;
	return KErrNone;
}

EXPORT_C TInt Pmb8876Dsp::PublishPlayback(TUint aChannel) {
	if (aChannel || !ThePlaybackOpen || !ThePcm.iPrepared)
		return KErrNotReady;
	ThePcm.iPrepared = EFalse;
	DSP_COM_SET = KPcmFlag;
	if (ThePcmStarted)
		return KErrNone;
	ThePcmStarted = ETrue;
	return ConfigurePcm(ETrue);
}
