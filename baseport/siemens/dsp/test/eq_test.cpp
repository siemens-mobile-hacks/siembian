#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>
#include "stereo_capture.h"
#include "filter_script.h"

#include "rate_change.h"
#include "../equalizer_module.h"
#include "../../../drivers/isi/split_history.h"

#ifdef DSP_JTAB_MODULES
const TBool KStockOnly = EFalse;
#else
const TBool KStockOnly = ETrue;
#endif

static TPcmRateChange TheRateChange;
static TDynamicDfcQue* TheQueue;
static TDfc* TheReady;
static TBool TheE71;
static TInt TheBlock;
static NTimer TheRetry;
static TInt TheRetries;
static TInt TheDeferrals;
static TMdaifEqualizer TheReference;
static TSplitEq TheFit;
static TInt TheFallbacks;
static TInt TheProfileUpdates;
const TInt KSplitPeak = 12288;
static TUint16 ThePcm[KDspPcmWords];

enum TPhase {
	EBypass, EImpulse, EHold, EClear, EStereo, ERestore, ESoftBass, EDspBass, ESoftMid, EDspMid,
	EFiveBands, EResidual, ESoftStereo, EResidualStereo, EHeadroom, ETail,
	ECascade, ECascadeStereo, EWideStereo, EWideMono, EWideProfile, EWidePair, EEnd
};
static TPhase ThePhase;
static TInt TheTrial;
struct TTrial {
	TInt iMask;
	TBool iQuiet;
};
static const TTrial KTrials[] = {
	{ 0, EFalse }, { 7, EFalse }, { 31, EFalse }, { 63, EFalse }, { 63, ETrue }
};
const TInt KBlocksPerTone = 15;
const TInt KBlocksPerPhase = 3 * KBlocksPerTone;
const TInt KSweepBlocks = 9 * KBlocksPerTone;

static TAudioCommand TheFilter;
static TDfc* ThePeer;
static TInt ThePeerBlock;
static TInt TheRate;
enum TStockRun { EFilter, EControl, EProfiles, EProfileControl, ERateChange };
static TStockRun TheRun;
static TUint16 TheExtra;
static TUint16 TheSecond[KDspPcmWords];

static TInt SetExtra(TPhase aPhase, TUint16 aSelector = 0) {
	TInt count = TheE71 ? 2 : 4;
	TInt words = TheE71 ? 11 : 6;
	TUint16 selector = TheE71 ? 0x628a : 0x628d;
	if (aSelector) {
		selector = aSelector;
		count = 2;
	}
	for (TInt i = 0; i < count; ++i) {
		TUint16 job[] = {
			TUint16(aPhase == EBypass ? words : -words), selector,
			0, 0, 0, 0, 0x7fff, 0, 0, 0, 0, 0x7fff
		};
		if (aPhase == EHeadroom && i < 2) {
			// B1 doubles the previous input sample after the last feedback section.
			job[2] = 0x7fff;
			job[6] = 0;
		} else if (aPhase == EStereo) {
			if (!i)
				job[6] = 0x4000;
			if (i == count - 1)
				job[words] = 0x2000;
		}
		TInt r = DspConfigureAudioJob(job, words + 1);
		if (r != KErrNone)
			return r;
		selector += 0x101;
	}
	return KErrNone;
}

static TInt ConfigureEffects(TPhase aPhase, TBool aSplit) {
	TUint8 effects[438] = {};
	effects[5] = 2;
	effects[7] = 0x32;
	effects[8] = 1;
	effects[9] = 0x94;
	effects[411] = 0x33;
	effects[413] = 0x44;
	for (TInt i = 0; i < 5; ++i) {
		TUint16 gain = 0x3f80;
		if (aPhase == EFiveBands) {
			gain = (i & 1) ? 0x3f40 : 0x3fc0;
		} else if (aPhase == ESoftStereo) {
			gain = (i & 1) ? 0x3fc0 : 0x3f40;
		} else if ((aPhase == ESoftBass && !i) || (aPhase == ESoftMid && i == 2)) {
			gain = 0x4000;
		}
		effects[300 + 24 * i] = gain >> 8;
		effects[301 + 24 * i] = gain & 0xff;
	}
	TheReference.Reset();
	if (!TheReference.Configure(effects, sizeof(effects)))
		return KErrArgument;
	if (!aSplit)
		return KErrNone;
	TInt gains[5];
	TheReference.GetGains(gains);
	++TheProfileUpdates;
	return TheFit.Fit(gains);
}

struct TCascade {
	TInt16 iScaled[3][6];
	TInt16 iExtra[2][5];
};

static TInt ConfigureCascade(TPhase aPhase) {
	static const TCascade KProfiles[] = {
		{
			{
				{ 16384, -16756, -32640, 16661, 32514, 16852 },
				{ 9235, -28502, -32266, 28196, 31793, 28834 },
				{ 9183, -29912, -30710, 27491, 29091, 32758 }
			}, {
				{ -24952, -23794, 23310, 20642, 32760 },
				{ 5086, 5720, 5376, 11426, 32760 }
			}
		}, {
			{
				{ 16333, -16989, -32640, 16941, 32514, 17038 },
				{ 9606, -27129, -32266, 26538, 31793, 27745 },
				{ 7993, -31155, -30710, 29997, 29091, 32758 }
			}, {
				{ -21892, -23794, 16371, 20642, 32760 },
				{ 6519, 5720, 15432, 11426, 32760 }
			}
		}
	};
	const TCascade& profile = KProfiles[aPhase - ECascade];
	TInt jobs = TheE71 ? 2 : 4;
	TInt words = TheE71 ? 10 : 5;
	TUint16 code[112] = {};
	TInt mask = KTrials[TheTrial].iMask;
	TInt pc = TAudioScript::ESetVolume + 1;
	code[TAudioScript::EOpen] = pc;
	code[pc++] = 0;
	code[pc++] = (5 + jobs + (mask ? 2 : 0)) << 10;
	code[pc++] = (EJTabReset << 9) | 1;
	code[pc++] = 0x6021;
	code[pc++] = (EJTabBank << 9) | 1;
	code[pc++] = 1;
	if (mask) {
		for (TInt side = 0; side < 2; ++side) {
			code[pc++] = (EDConfJTab << 9) | 2;
			code[pc++] = 0x6064 + side;
			code[pc++] = mask;
		}
	}
	for (TInt side = 0; side < 2; ++side) {
		code[pc++] = (EDConfJTab << 9) | 21;
		code[pc++] = 0x6059 + side;
		code[pc++] = 0;
		memcpy(code + pc, profile.iScaled, sizeof(profile.iScaled));
		pc += 18;
		code[pc++] = 0;
	}
	for (TInt i = 0; i < jobs; ++i) {
		code[pc++] = (EDConfJTab << 9) | (words + 1);
		code[pc++] = (TheE71 ? 0x600a : 0x600d) + i;
		memcpy(code + pc, profile.iExtra[i / 2], words * sizeof(TInt16));
		pc += words;
	}
	code[pc++] = (EDConfJTab << 9) | 2;
	code[pc++] = 0x6006;
	code[pc++] = 0;

	return RunFilterScript(code, pc);
}

static TInt ConfigureWideProfile() {
	static const TUint16 KBass[] = {
		TUint16(-16756), TUint16(-32640), 16661, 32514, 16852,
		TUint16(-28502), TUint16(-32266), 28196, 31793, 28834
	};
	static const TUint16 KHigh[] = {
		20704, TUint16(-29912), TUint16(-30710), 27491, 29091, 32758,
		8192, TUint16(-24952), TUint16(-23794), 23310, 20642, 32760,
		8192, 5086, 5720, 5376, 11426, 32760
	};
	TUint16 code[90] = {};
	TInt pc = TAudioScript::ESetVolume + 1;
	code[TAudioScript::EOpen] = pc;
	code[pc++] = 0;
	code[pc++] = 5 << 10;
	code[pc++] = (EJTabReset << 9) | 1;
	code[pc++] = 0x6021;
	code[pc++] = (EJTabBank << 9) | 1;
	code[pc++] = 0;
	code[pc++] = (EDConfJTab << 9) | 11;
	code[pc++] = 0x6051;
	memcpy(code + pc, KBass, sizeof(KBass));
	pc += 10;
	code[pc++] = (EDConfJTab << 9) | 21;
	code[pc++] = 0x6059;
	code[pc++] = 0;
	memcpy(code + pc, KHigh, sizeof(KHigh));
	pc += 18;
	code[pc++] = 0;
	code[pc++] = (EDConfJTab << 9) | 2;
	code[pc++] = 0x6006;
	code[pc++] = 0;
	return RunFilterScript(code, pc);
}

static TInt ConfigureWideBass(TBool aStereo) {
	const TUint16 KScript[] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		21, 0, 0, 0, 0,
		0, 5 << 10,
		(EJTabReset << 9) | 1, 0x6021,
		(EJTabBank << 9) | 1, TUint16(aStereo),
		(EDConfJTab << 9) | 11, 0x6051,
		TUint16(-32513), TUint16(-32640), 32261, 32514, 32767,
		0, 0, 0, 0, 32767,
		(EDConfJTab << 9) | 1, 0x6002,
		(EDConfJTab << 9) | 2, 0x6006, 0
	};
	return RunFilterScript(KScript, sizeof(KScript) / sizeof(TUint16));
}

static TInt Configure(TPhase aPhase) {
	if (KStockOnly && aPhase != ECascade) {
		static const TUint16 KBypass[] = {
			0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
			21, 0, 0, 0, 0,
			0, 3 << 10,
			(EJTabReset << 9) | 1, 0x6021,
			(EJTabBank << 9) | 1, 1,
			(EDConfJTab << 9) | 2, 0x6006, 0
		};
		return RunFilterScript(KBypass, sizeof(KBypass) / sizeof(TUint16));
	}
	if (aPhase == EWidePair) {
		static const TUint16 KScript[] = {
			0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
			21, 0, 0, 0, 0,
			0, 5 << 10,
			(EJTabReset << 9) | 1, 0x6021,
			(EJTabBank << 9) | 1, 1,
			(EDConfJTab << 9) | 8, 0x6000 | Equalizer::KJob, 0, 2048, 0xfc00, 2048, 0xfc00, 2048, 1,
			(EDConfJTab << 9) | 1, 0x6002,
			(EDConfJTab << 9) | 2, 0x6006, 0
		};
		return RunFilterScript(KScript, sizeof(KScript) / sizeof(TUint16));
	}
	if (aPhase == EWideProfile)
		return ConfigureWideProfile();
	if (aPhase == EWideStereo || aPhase == EWideMono)
		return ConfigureWideBass(aPhase == EWideStereo);
	if (aPhase == ECascade || aPhase == ECascadeStereo)
		return ConfigureCascade(aPhase);
	TUint16 job[] = {
		21, 0x60d9, 0,
		0x2000, 0, 0, 0, 0, 0x7fff,
		0x2000, 0, 0, 0, 0, 0x7fff,
		0x2000, 0, 0, 0, 0, 0x7fff, 0
	};
	if (aPhase == EBypass) {
		TUint16 clear[] = { 1, 0x6021 };
		TInt r = DspConfigureAudioJob(clear, 2);
		if (r == KErrNone)
			r = DspConfigureAudioJob(job, 22);
		job[1] = 0x61da;
		if (r == KErrNone)
			r = DspConfigureAudioJob(job, 22);
		if (r == KErrNone)
			r = SetExtra(aPhase);
		if (r != KErrNone)
			return r;
		TUint16 mix[] = { 2, TUint16(TheE71 ? 0x6486 : 0x6686), 0 };
		return DspConfigureAudioJob(mix, 3);
	}

	job[0] = TUint16(-21);
	if (aPhase == EImpulse) {
		job[4] = 0x1000;
		job[5] = 0xe000;
		job[6] = 0xf000;
		job[7] = 0x2000;
		job[8] = 0x4000;
	} else if (aPhase == EHold || aPhase == EClear) {
		job[5] = 0xc000;
		job[8] = 0;
		job[21] = aPhase == EHold;
	} else if (aPhase == EDspBass || aPhase == EDspMid) {
		// Isolated MDAIF bands 0 and 2 at gain 2.0. The order is Q13 scale, then Q15 b1/2, a1/2, b2, a2, b0.
		static const TInt16 KBass[] = { 8224, -32513, -32640, 32261, 32514, 32767 };
		static const TInt16 KMid[] = { 8652, -29077, -30710, 25804, 29091, 32766 };
		memcpy(job + 3, aPhase == EDspBass ? KBass : KMid, sizeof(KBass));
	} else if (aPhase == EResidual || aPhase == EResidualStereo || aPhase == EHeadroom) {
		memcpy(job + 3, TheFit.iWords, sizeof(TheFit.iWords));
	} else if (aPhase == EStereo) {
		job[3] = 0x1000;
		job[9] = 0x1000;
		job[15] = 0x4000;
	}
	TInt r = DspConfigureAudioJob(job, 22);
	if (r == KErrNone && aPhase == EClear) {
		job[1] = 0x61da;
		r = DspConfigureAudioJob(job, 22);
	}
	if (r == KErrNone && (aPhase == EStereo || aPhase == ERestore || aPhase == EHeadroom || aPhase == ETail))
		r = SetExtra(aPhase);
	return r;
}

static void Fill(TBool aConstant) {
	for (TInt i = 0; i < KDspPcmWords / 2; ++i) {
		TBool active = aConstant || i % 32 == 31;
		ThePcm[2 * i] = active ? 4096 : 0;
		ThePcm[2 * i + 1] = active ? 2048 : 0;
	}
}

static TInt Sine(TUint32 aAngle) {
	static const TInt16 KQuarter[] = {
		0, 401, 799, 1189, 1567, 1931, 2276, 2598, 2896, 3166, 3406, 3612, 3784, 3920, 4017, 4076, 4096
	};
	TInt index = aAngle >> 26;
	TInt offset = index & 15;
	TInt value = KQuarter[(index & 16) ? 16 - offset : offset];
	return (index & 32) ? -value : value;
}

static void Sweep(TPhase aPhase) {
	static TUint32 leftAngle;
	static TUint32 rightAngle;
	if (!TheBlock) {
		leftAngle = 0;
		rightAngle = 0;
	}
	static const TInt KHz[] = { 0, 30, 60, 180, 240, 880, 3500, 10000, 16000 };
	TInt tone = TheBlock / KBlocksPerTone;
	if (aPhase == EWidePair) {
		if (TheBlock >= KSweepBlocks) {
			memclr(ThePcm, sizeof(ThePcm));
			return;
		}
		TUint32 left = (TUint64(KHz[tone]) << 32) / 48000;
		TUint32 right = (TUint64(KHz[tone ? 9 - tone : 0]) << 32) / 48000;
		for (TInt i = 0; i < KDspPcmWords; i += 2) {
			ThePcm[i] = Sine(leftAngle);
			ThePcm[i + 1] = Sine(rightAngle);
			leftAngle += left;
			rightAngle += right;
		}
		if (TheBlock == 3)
			ThePcm[0] = 12000;
		return;
	}
	if (aPhase >= EWideStereo) {
		TBool paired = aPhase == EWideStereo;
		TInt hz = aPhase == EWideProfile ? KHz[tone] : 30 << tone;
		TUint32 step = (TUint64(hz) << 32) / 48000;
		for (TInt i = 0; i < KDspPcmWords; ++i) {
			ThePcm[i] = Sine(leftAngle);
			if (paired)
				ThePcm[++i] = 0;
			leftAngle += step;
		}
		if (!hz && TheBlock == 3)
			ThePcm[0] = 12000;
		return;
	}
	TBool stereo = aPhase >= ESoftStereo && aPhase != ECascade;
	TInt leftHz;
	TInt rightHz = 0;
	TInt leftGain = 1;
	TInt rightGain = 0;
	if (stereo) {
		static const TInt KLeft[] = { 0, 30, 180, 240, 880, 3500, 10000, 240, 3500 };
		static const TInt KRight[] = { 0, 10000, 3500, 880, 240, 180, 30, 3500, 240 };
		leftHz = KLeft[tone];
		rightHz = KRight[tone];
		leftGain = tone >= 7 ? 8 : 2;
		rightGain = tone >= 7 ? 8 : 4;
	} else if (aPhase >= EFiveBands) {
		leftHz = KHz[tone];
	} else {
		leftHz = (aPhase <= EDspBass ? 30 : 440) << tone;
	}
	TUint32 leftStep = (TUint64(leftHz) << 32) / 48000;
	TUint32 rightStep = (TUint64(rightHz) << 32) / 48000;
	for (TInt i = 0; i < KDspPcmWords; i += 2) {
		ThePcm[i] = Min(32767, Sine(leftAngle) * leftGain);
		ThePcm[i + 1] = Min(32767, Sine(rightAngle) * rightGain);
		leftAngle += leftStep;
		rightAngle += rightStep;
	}
	if (aPhase >= EFiveBands && TheBlock == 3)
		ThePcm[stereo ? 1 : 0] = stereo ? -24000 : 12000;
	if (aPhase == ECascade && KTrials[TheTrial].iQuiet) {
		for (TInt i = 0; i < KDspPcmWords; i += 2)
			ThePcm[i] = TInt16(ThePcm[i]) / 16;
	}
	if (aPhase == EResidual || aPhase == EResidualStereo || aPhase == EHeadroom) {
		if (!TheBlock)
			TheReference.Reset();
		TheReference.ProcessResidual(ThePcm, KDspPcmWords, TheFit.iPass, TheFit.iLow, aPhase == EHeadroom);
	} else if (aPhase == ESoftBass || aPhase == ESoftMid || aPhase == EFiveBands || aPhase == ESoftStereo) {
		TheReference.Process(ThePcm, KDspPcmWords);
	}
}

static TInt SetStockFilter(TBool aHalf, TPhase aGain) {
	TheFilter.iArgs[0] = TUint16(-21);
	TheFilter.iArgs[3] = aHalf ? 0x1000 : 0x2000;
	TInt r = DspConfigureAudioJob(TheFilter.iArgs, TheFilter.iCount);
	return r == KErrNone ? SetExtra(aGain, TheExtra) : r;
}

static TInt StartStockScript(TAudioScript& script) {
	script.iSelectors[TAudioScript::EFormat] = 10;
	script.iSelectors[TAudioScript::EMMiOpt] = 2;
	script.iSelectors[TAudioScript::EVolume] = 10;
	script.iSelectors[TAudioScript::ESMVoice] = TheRate == 48000 ? 8 : 7;
	script.iSelectors[TAudioScript::ESampleChn] = 1;
	return script.Start(TAudioScript::EOpen, TheE71 ? TAudioScript::EE71 : TAudioScript::EEl71);
}

// Compare the filter and control runs with the same initial speaker gain.
static TInt ResetE71Gain() {
	TAudioScript script = TAudioScript();
	script.iSelectors[TAudioScript::EAsp] = 2;
	TInt r = StartStockScript(script);
	if (r != KErrNone)
		return r;
	TAudioCommand command = {};
	TBool reset = EFalse;
	while ((r = script.Next(command)) == KErrNone) {
		if (command.iOpcode == EDConfJTab && (command.iArgs[1] & 0xe07f) == 0x6039) {
			r = DspConfigureAudioJob(command.iArgs, command.iCount);
			if (r != KErrNone)
				return r;
			reset = ETrue;
		} else if (command.iOpcode == EDSetVol && reset) {
			return DspCommand(1, EDSetVol, command.iArgs, command.iCount);
		}
	}
	return r == KErrEof ? KErrNotFound : r;
}

static TInt InsertStockGain() {
	TAudioScript script = TAudioScript();
	TInt r = StartStockScript(script);
	if (r != KErrNone)
		return r;
	TheExtra = 0;
	TheFilter.iCount = 0;
	TAudioCommand command = {};
	while ((r = script.Next(command)) == KErrNone) {
		if (command.iOpcode != EDConfJTab || (command.iArgs[1] >> 13) != 3)
			continue;
		TUint16& selector = command.iArgs[1];
		if ((selector & 0x7f) == 0x59) {
			TheFilter = command;
		} else if ((selector & 0x7f) == 0x5a) {
			if (TheFilter.iCount != 22 || TheFilter.iArgs[3] != 0x2000)
				return KErrCorrupt;
			TheExtra = (selector & 0xff00) + (TheE71 ? 0x18a : 0x18d);
			r = SetExtra(EBypass, TheExtra);
		} else if (TheExtra) {
			selector += 0x200;
			r = DspConfigureAudioJob(command.iArgs, command.iCount);
		}
		if (r != KErrNone)
			return r;
	}
	if (r != KErrEof)
		return r;
	return TheExtra ? KErrNone : KErrNotFound;
}

static void Opened(TInt aResult);

static void OpenStock(TInt aRate) {
	TheRate = aRate;
	TheBlock = 0;
	TInt r = Pmb8876Dsp::OpenPlayback(0, TheRate);
	if (r != KRequestPending)
		Opened(r);
}

static TInt RetryFilter(TInt r) {
	if (r != KErrInUse) {
		TheRetries = 0;
		return r;
	}
	if (TheRetries == 3)
		return KErrTimedOut;
	++TheRetries;
	++TheDeferrals;
	r = TheRetry.OneShot(1, *TheReady);
	return r == KErrNone ? KRequestPending : r;
}

enum TStockPhase {
	ESeparate, ESeparateHalf, ESeparateGain, ESeparateRestore,
	EFirstOnly, ESecondOnly, EMixed, EMixedHalf, EMixedGain, EMixedRestore, EStockEnd
};

static void FillFullScale(TStockPhase aPhase) {
	for (TInt i = 0; i < KDspPcmWords / 2; ++i) {
		TInt first = aPhase == ESecondOnly ? 0 : Sine((TUint64(i % 20) << 32) / 20) * 8;
		TInt second = aPhase == EFirstOnly ? 0 : Sine(TUint32(i) << 27) * 8;
		ThePcm[2 * i] = Min(32767, first);
		ThePcm[2 * i + 1] = Min(32767, first);
		TheSecond[2 * i] = Min(32767, second);
		TheSecond[2 * i + 1] = Min(32767, -second);
	}
}

static void FinishRateChange(TInt aResult) {
	TheRetry.Cancel();
	TheRateChange.Cancel();
	TInt second = Pmb8876Dsp::ClosePlayback(1);
	TInt first = Pmb8876Dsp::ClosePlayback(0);
	ThePeer->Cancel();
	TheReady->Cancel();
	if (aResult == KErrNone)
		aResult = second == KErrNone ? first : second;
	Kern::Printf("EQ filter deferrals %d", TheDeferrals);
	Kern::Printf("EQ profile fits %d, peak fallbacks %d", TheProfileUpdates, TheFallbacks);
	Kern::Printf("EQ regression result %d", aResult);
}

static void SendPeer(TAny*) {
	TInt r = KErrNone;
	// Flush the 220-frame lookahead before removing group 5 at either rate.
	const TInt KMusicEnd = 2 * KBlocksPerPhase;
	const TInt KVoiceStart = KMusicEnd + 1;
	const TInt KVoiceEnd = KVoiceStart + 30;
	const TInt KMusicStart = KVoiceEnd + 2;
	TBool voice = ThePeerBlock >= KVoiceStart && ThePeerBlock < KMusicStart;
	TBool drain = ThePeerBlock == KMusicEnd || (ThePeerBlock >= KVoiceEnd && voice);
	if (ThePeerBlock == KVoiceStart || ThePeerBlock == KMusicStart) {
		r = TheRateChange.Reopen(voice ? 8000 : 48000, *ThePeer);
		if (r == KRequestPending)
			return;
	}
	if (r == KErrNone)
		r = Pmb8876Dsp::WritePlayback(1, TheSecond, drain ? 0 : (voice ? KDspPcmWords / 2 : KDspPcmWords));
	if (r != KErrNone) {
		FinishRateChange(r);
		return;
	}
	++ThePeerBlock;
	Pmb8876Dsp::NotifyPlayback(1, ThePeer);
}

static void SendCarrier(TAny*) {
	TInt r = KErrNone;
	if (TheBlock == KBlocksPerPhase || TheBlock == 5 * KBlocksPerPhase) {
		r = RetryFilter(Pmb8876Dsp::CheckPlaybackProcessed(0));
		if (r == KRequestPending)
			return;
		if (r == KErrNone) {
			TBool enable = TheBlock == KBlocksPerPhase;
			r = SetStockFilter(enable, enable ? EHeadroom : ERestore);
		}
	}
	if (r == KErrNone && TheBlock < 6 * KBlocksPerPhase) {
		r = Pmb8876Dsp::WritePlayback(0, ThePcm, KDspPcmWords);
		if (r == KErrNone) {
			++TheBlock;
			Pmb8876Dsp::NotifyPlayback(0, TheReady);
			return;
		}
	}
	FinishRateChange(r);
}

static TInt PrepareProfile(TInt aPhase) {
	static TSplitHistory history;
	static TBool software;
	TInt block = TheBlock % KBlocksPerPhase;
	TBool first = aPhase == 2 || aPhase == 5;
	TBool active = first || aPhase == 3 || aPhase == 6;
	TInt level = aPhase < 5 || (aPhase == 5 && block < 9) ? 2 : 8;
	for (TInt i = 0; i < KDspPcmWords / 2; ++i) {
		TInt left = Min(32767, Sine((TUint64(i % 20) << 32) / 20) * level);
		TInt right = Min(32767, Sine(TUint32(i) << 26) * level);
		ThePcm[2 * i] = left;
		ThePcm[2 * i + 1] = aPhase ? right : left;
		TheSecond[2 * i + 1] = aPhase ? Sine((TUint64(i % 10) << 32) / 10) : 0;
	}
	if (aPhase == 2 && (block == 5 || block == 12)) {
		TInt r = RetryFilter(Pmb8876Dsp::CheckPlaybackProcessed(0));
		if (r != KErrNone)
			return r;
		r = Pmb8876Dsp::SetPlaybackGain(0, block == 5 ? 16384 : 32768);
		if (r != KErrNone)
			return r;
	}
	if (aPhase == 3 && block >= 33) {
		TUint32 seed = 42 + block;
		for (TInt channel = 0; channel < 2; ++channel) {
			TInt previous = 0;
			for (TInt i = channel; i < KDspPcmWords; i += 8) {
				seed = 1664525u * seed + 1013904223u;
				TInt next = i + 8 >= KDspPcmWords ? 0 : TInt(seed >> 18) - 8192;
				for (TInt j = 0; j < 4; ++j)
					ThePcm[i + 2 * j] = previous + (next - previous) * j / 4;
				previous = next;
			}
		}
		if (block == 38)
			ThePcm[KDspPcmWords - 1] = 0x8000;
	}
	if (!block && active && !TheRetries) {
		TInt r = ConfigureEffects(first ? EFiveBands : ESoftStereo, TheRun == EProfiles);
		if (r != KErrNone && r != KErrNotSupported)
			return r;
		software = TheRun == EProfileControl || r == KErrNotSupported;
	}
	TBool fallback = EFalse;
	if (active && !software) {
		for (TInt i = 0; i < KDspPcmWords; ++i) {
			if (Abs(TInt(TInt16(ThePcm[i]))) > KSplitPeak) {
				fallback = ETrue;
				break;
			}
		}
	}
	if (TheRun == EProfiles && ((!block && aPhase >= 2) || fallback)) {
		TBool split = active && !software && !fallback;
		TInt r = RetryFilter(Pmb8876Dsp::SetPlaybackFilter(split ? &TheFit.iWords : NULL, active));
		if (r != KErrNone)
			return r;
	}
	if (!active)
		return KErrNone;
	if (fallback) {
		if (block)
			history.Restore(TheReference);
		software = ETrue;
		++TheFallbacks;
	}
	if (software) {
		TheReference.Process(ThePcm, KDspPcmWords);
	} else {
		history.Process(TheReference, TheFit, ThePcm);
	}
	if (TheRun == EProfileControl) {
		// Match the B1 delay before the stock compressor sees the software reference.
		static TUint16 delayed[2];
		if (!block)
			memclr(delayed, sizeof(delayed));
		for (TInt i = 0; i < KDspPcmWords; ++i) {
			TUint16 sample = ThePcm[i];
			ThePcm[i] = delayed[i & 1];
			delayed[i & 1] = sample;
		}
	}
	return KErrNone;
}

static void SendStock(TAny*) {
	if (TheBlock && !Pmb8876Dsp::PlaybackReady(1)) {
		Pmb8876Dsp::NotifyPlayback(1, TheReady);
		return;
	}
	TInt r = KErrNone;
	TInt phase = TheBlock / KBlocksPerPhase;
	TBool profiles = TheRun == EProfiles || TheRun == EProfileControl;
	TInt end = profiles ? 8 : EStockEnd;
	if (profiles && phase < end) {
		r = PrepareProfile(phase);
		if (r == KRequestPending)
			return;
	} else if (!profiles && !(TheBlock % KBlocksPerPhase)) {
		if (phase >= EFirstOnly && phase <= EMixed)
			FillFullScale(TStockPhase(phase));
		TBool separate = phase >= ESeparateHalf && phase <= ESeparateRestore;
		TBool mixed = phase >= EMixedHalf && phase <= EMixedRestore;
		if (TheRun == EFilter && (separate || mixed)) {
			r = RetryFilter(Pmb8876Dsp::CheckPlaybackProcessed(0));
			if (r == KRequestPending)
				return;
			if (r == KErrNone) {
				TBool half = phase != ESeparateRestore && phase != EMixedRestore;
				TBool gain = phase == ESeparateGain || phase == EMixedGain;
				r = SetStockFilter(half, gain ? EHeadroom : ERestore);
			}
		}
	}
	if (r == KErrNone && phase < end) {
		r = Pmb8876Dsp::PreparePlayback(0, ThePcm, KDspPcmWords);
		if (r == KErrNone && TheRun == EProfiles && !TheBlock &&
			Pmb8876Dsp::SetPlaybackFilter(NULL, EFalse) != KErrInUse)
			r = KErrCorrupt;
		if (r == KErrNone)
			r = Pmb8876Dsp::PublishPlayback(0);
		if (r == KErrNone)
			r = Pmb8876Dsp::WritePlayback(1, TheSecond, TheRate == 48000 ? KDspPcmWords : KDspPcmWords / 2);
		if (r == KErrNone) {
			++TheBlock;
			Pmb8876Dsp::NotifyPlayback(0, TheReady);
			return;
		}
	}
	TInt second = Pmb8876Dsp::ClosePlayback(1);
	TInt first = Pmb8876Dsp::ClosePlayback(0);
	if (r == KErrNone)
		r = second == KErrNone ? first : second;
	if (r == KErrNone && TheRate == 48000) {
		OpenStock(44100);
		return;
	}
	if (r == KErrNone) {
		TheRun = TStockRun(TheRun + 1);
		OpenStock(48000);
		return;
	}
	Kern::Printf("EQ run %d rate %d block %d status %d", TheRun, TheRate, TheBlock, r);
	Kern::Printf("EQ filter deferrals %d", TheDeferrals);
	Kern::Printf("EQ regression result %d", r);
}

static void Send(TAny*) {
	TPhase phase = ThePhase;
	TBool sweep = (phase >= EFiveBands && phase < ETail) || phase == ECascade ||
		phase == ECascadeStereo || phase == EWideProfile || phase == EWidePair;
	TInt blocks = sweep ? KSweepBlocks : KBlocksPerPhase;
	if (phase == EWidePair)
		blocks += KBlocksPerTone;
	TInt r = KErrNone;
	if (phase != EEnd) {
		if (!TheRetries) {
			if (!TheBlock) {
				Fill(EFalse);
				if (phase == ESoftBass || phase == ESoftMid || phase == EFiveBands || phase == ESoftStereo)
					r = ConfigureEffects(phase, !KStockOnly && (phase == EFiveBands || phase == ESoftStereo));
			}
			if (phase == EImpulse && TheBlock == blocks - 10)
				Fill(ETrue);
			if (r == KErrNone && phase >= ESoftBass && phase != ETail)
				Sweep(phase);
			if (r == KErrNone)
				r = Pmb8876Dsp::PreparePlayback(0, ThePcm, KDspPcmWords);
		}
		if (r == KErrNone && !TheBlock) {
			if (phase != EBypass) {
				r = RetryFilter(Pmb8876Dsp::CheckPlaybackProcessed(0));
				if (r == KRequestPending)
					return;
			}
			if (r == KErrNone)
				r = Configure(phase);
		}
		if (r == KErrNone)
			r = Pmb8876Dsp::PublishPlayback(0);
		if (r == KErrNone) {
			if (++TheBlock == blocks) {
				TheBlock = 0;
				if (!KStockOnly) {
					ThePhase = TPhase(phase + 1);
				} else if (phase == EBypass) {
					ThePhase = EFiveBands;
				} else if (phase == EFiveBands) {
					ThePhase = ECascade;
				} else if (phase == ECascade) {
					if (++TheTrial == TInt(sizeof(KTrials) / sizeof(KTrials[0])))
						ThePhase = ETail;
				} else {
					ThePhase = EEnd;
				}
			}
			Pmb8876Dsp::NotifyPlayback(0, TheReady);
			return;
		}
	}
	TInt close = Pmb8876Dsp::ClosePlayback();
#ifdef DSP_JTAB_MODULES
	if (close == KErrNone) {
		TInt release = Equalizer::KModule.SetInstalled(EFalse);
		if (r == KErrNone)
			r = release;
	}
	if (r == KErrNone && close == KErrNone) {
		OpenStock(48000);
		return;
	}
#endif
	Kern::Printf("EQ regression result %d", r == KErrNone ? close : r);
}

static void Opened(TInt aResult) {
	if (aResult == KErrNone) {
		TUint8 expected = TheRate == 44100 ? 0x73 : 0x83;
		if (Pasic::Register(D1094XX_SAMPLE_RATE) != expected)
			aResult = KErrCorrupt;
		else
			aResult = EnableStereoCapture();
		if (aResult != KErrNone)
			Pmb8876Dsp::ClosePlayback();
	}
	if (aResult != KErrNone) {
		Kern::Printf("EQ open regression result %d", aResult);
		return;
	}
	if (TheRate) {
		TInt r = TheE71 ? ResetE71Gain() : KErrNone;
		if (r == KErrNone && TheRun == EProfiles)
			r = Pmb8876Dsp::SetPlaybackFilter(NULL, EFalse);
		else if (r == KErrNone && (TheRun == EFilter || TheRun == ERateChange))
			r = InsertStockGain();
		if (r == KErrNone)
			r = Pmb8876Dsp::OpenPlayback(1, TheRate == 48000 ? 48000 : 22050);
		if (r != KErrNone) {
			Pmb8876Dsp::ClosePlayback();
			Kern::Printf("EQ stock regression result %d", r);
			return;
		}
		TInt period = TheRate == 48000 ? 10 : 20;
		for (TInt i = 0; i < KDspPcmWords / 2; ++i) {
			ThePcm[2 * i] = Sine((TUint64(i % 20) << 32) / 20);
			ThePcm[2 * i + 1] = 0;
			TheSecond[2 * i] = 0;
			TheSecond[2 * i + 1] = Sine((TUint64(i % period) << 32) / period);
		}
		if (TheRun == ERateChange) {
			TheReady->SetFunction(SendCarrier);
			ThePeer->Enque();
		} else {
			TheReady->SetFunction(SendStock);
		}
		TheReady->Enque();
		return;
	}
	TheReady->SetFunction(Send);
	Send(NULL);
}

#ifdef DSP_JTAB_MODULES
static TInt CheckInstallation() {
	TInt r = Equalizer::KModule.SetInstalled(ETrue);
	if (r != KErrNone)
		return r;
	if (Equalizer::KModule.SetInstalled(ETrue) != KErrInUse)
		return KErrCorrupt;
	r = Equalizer::KModule.SetInstalled(EFalse);
	if (r != KErrNone)
		return r;
	TDspJTabModule conflict = Equalizer::KModule;
	++conflict.iEntry;
	if (conflict.SetInstalled(ETrue) != KErrInUse)
		return KErrCorrupt;
	return Equalizer::KModule.SetInstalled(ETrue);
}
#endif

static void Start(TAny*) {
	TInt r = KErrNone;
#ifdef DSP_JTAB_MODULES
	r = CheckInstallation();
	Kern::Printf("EQ stereo module load %d", r);
#endif
	if (r == KErrNone)
		r = Pasic::SetSampleRate(EPasicAdc, 3);
	if (r == KErrNone)
		r = Pmb8876Dsp::SetPlaybackVolume(10, 0);
	if (r == KErrNone)
		r = Pmb8876Dsp::OpenPlayback();
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = DspInit();
	if (r != KErrNone)
		return r;
	TheE71 = static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid == KHwidE71;
	_LIT(KName, "EqTest");
	r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	TheReady = new TDfc(Start, NULL, TheQueue, 1);
	if (!TheReady)
		return KErrNoMemory;
	ThePeer = new TDfc(SendPeer, NULL, TheQueue, 1);
	if (!ThePeer) {
		delete TheReady;
		return KErrNoMemory;
	}
	TheReady->Enque();
	return KErrNone;
}
