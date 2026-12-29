#include <e32cmn.h>
#include "audio_script.h"

static const TUint16 KEl71Script[] = {
#include <el71-audio.inc>
};
static const TUint16 KE71Script[] = {
#include <e71-audio.inc>
};

struct TAudioScriptHeader {
	TUint16 iVersion;
	TUint16 iHwids[2];
	TUint16 iMaskRom;
};

#define ROUTE(name) (1u << (name))
#define JOB(routes, mask, job) { routes, EDConfJTab, mask, job }
#define COMMAND(routes, opcode) { routes, opcode, 0, 0 }

const TUint16 KAnySlot = 0xe0ff;
const TUint16 KAnySlotOrBank = 0xe07f;
const TUint16 KAnyJob = 0xe000;
const TUint16 KJobNumber = 0x7f;
const TUint16 KOutputGroup = 0x6000;
const TUint16 KFirstMovedSlot = 0x200;
const TUint16 KAfeOutput = 6;
const TUint16 KToneGroupInput = 4;

const TUint KAddRoutes = ROUTE(EAddPcm) | ROUTE(EAddVoice) | ROUTE(EAddPcmToMidi) | ROUTE(EAddMidi);
const TUint KAddToSpeaker = ROUTE(EAddPcm) | ROUTE(EAddVoice);
const TUint KAddToMidi = ROUTE(EAddPcmToMidi);
const TUint KAddPcmRoutes = KAddToSpeaker | KAddToMidi;
const TUint KPartialRoutes = ROUTE(EOpenEarpiece) | ROUTE(ERestorePcm) | ROUTE(ERestoreWired) |
	ROUTE(EMoveSpeakerFilters);

// A partial route runs only these commands. PCM0 owns the speaker filters, so its return restores
// only its input and group 3 while PCM1 keeps the DAC running.
static const TScriptMatch KPartialCommands[] = {
	COMMAND(ROUTE(EOpenEarpiece), EDConf2S),
	COMMAND(ROUTE(EOpenEarpiece), EDSetVol),
	COMMAND(ROUTE(EOpenEarpiece), EDAfeVrx1),
	COMMAND(ROUTE(EOpenEarpiece), EWaitMs),
	COMMAND(ROUTE(ERestorePcm), EDConfPcmA),
	COMMAND(ROUTE(ERestorePcm) | ROUTE(EMoveSpeakerFilters), EDSetVol),
	JOB(ROUTE(ERestorePcm) | ROUTE(ERestoreWired) | ROUTE(EMoveSpeakerFilters), KAnyJob, KOutputGroup)
};

// The add table targets 32 kHz. DSP 0801 P:0B86 selects 6:1 for 8 kHz into a live 48 kHz sink.
// P:4AA6 must leave room for 320 * 6 words and a 96-word guard in the 2400-word ring.
#define COMMON_EDITS \
	{ COMMAND(KAddRoutes, EDSetLevels), ESkip, 0, 0 }, \
	{ COMMAND(ROUTE(EAddVoice), EDUser15), ESetArgument, 3, 2400 - 320 * 6 - 96 }, \
	{ JOB(ROUTE(EAddVoice), KAnySlotOrBank, 0xa057), ESetArgument, 2, 5 }

static const TScriptEdit KEl71Edits[] = {
	COMMON_EDITS,
	{ COMMAND(ROUTE(ERestorePcm), EDSetVol), ESkip, 0, 0 },
	{ COMMAND(ROUTE(EOpenReceiver), EDConfLib), ESetArgument, 10, 0 },
	{ COMMAND(ROUTE(EOpenReceiver), EDConfLib), ESetArgument, 12, KAfeOutput },
	{ JOB(ROUTE(EOpenReceiver), KAnySlot, 0x6006), ESetArgument, 2, 0 }
};

static const TScriptEdit KE71Edits[] = {
	COMMON_EDITS,
	// DSP 0801 P:13CC..13D0 skips group 0, including job 07, for the script's zero input.
	{ COMMAND(ROUTE(EOpenLoudspeaker), EDConfLib), ESetArgument, 10, KToneGroupInput },
	// P:E403 applies the shared ECFE gain before the PCM converter.
	{ JOB(KAddPcmRoutes, KJobNumber, 0x17), ESkip, 0, 0 },
	// The PCM0 add branch assumes an 8 kHz sink. Keep the active speaker clock.
	{ JOB(KAddToSpeaker, KJobNumber, 0x05), ESetArgument, 2, 0 },
	{ JOB(KAddToSpeaker, KJobNumber, 0x06), ESetArgument, 2, 0 },
	{ JOB(KAddToMidi, KJobNumber, 0x05), ESetArgument, 2, 0xfff9 },
	{ JOB(KAddToMidi, KJobNumber, 0x06), ESetArgument, 2, 0xfff9 },
	{ JOB(KAddToMidi, KJobNumber, 0x05), ESetJob, 0, 0x29 },
	// P:E1D0 skips the input gain on a zero level. Install silent oscillators before enabling the output.
	{ JOB(ROUTE(EOpenTone), 0xffff, 0x07), EMuteTone, 0, 0 }
};

// By TSiemensAudio
static const TAudioProfile KProfiles[] = {
	{ KEl71Script, sizeof(KEl71Script) / sizeof(TUint16), EEarpieceOnAfe | EStereoOverlay,
		KEl71Edits, sizeof(KEl71Edits) / sizeof(TScriptEdit) },
	{ KE71Script, sizeof(KE71Script) / sizeof(TUint16), EScriptSelectsAsp | EToneNeedsMutedInput,
		KE71Edits, sizeof(KE71Edits) / sizeof(TScriptEdit) }
};

const TInt KCountMask = 0x3f;
const TInt KAbsolute = 0x40;
const TInt KPacked = 0x80;

void TAudioJobs::Record(TInt16 aCount, TUint16 aSelector) {
	TInt group = aSelector >> 13;
	TInt slot = (aSelector >> 8) & 31;
	TInt job = aSelector & 0x7f;
	if (aCount > 0) {
		if (job == 1) {
			memclr(iSlots, sizeof(iSlots));
			memclr(iGroupFlags, sizeof(iGroupFlags));
			iSlots[0][0] = 1;
		} else if (job == 0x21) {
			memclr(iSlots[group], sizeof(iSlots[group]));
			if (!group)
				iSlots[0][0] = 1;
		} else {
			iSlots[group][slot] = job + 1;
		}
	}
	// P:4745 and P:4782..4785 replace the group flag even for a signed update.
	iGroupFlags[group] = aSelector & 0x80;
}

TInt TAudioJobs::UpdateSelector(TUint16 aJob) const {
	TInt group = aJob >> 13;
	TInt job = aJob & 0x7f;
	for (TInt slot = 0; slot < 32; ++slot) {
		if (iSlots[group][slot] == job + 1)
			return (group << 13) | (slot << 8) | iGroupFlags[group] | job;
	}
	return KErrNotReady;
}

// E71 v45 A0600B10 queries the volume script before selecting the route.
TInt TAudioScript::SelectAsp(const TAudioProfile& aProfile, TBool& aActive) {
	iSelectors[EAsp] = 2;
	TInt r = Start(ESetVolume, aProfile);
	if (r != KErrNone)
		return r;
	TAudioCommand command;
	do {
		r = Next(command);
	} while (r == KErrNone);
	if (r != KErrEof)
		return r;
	if (iAspQuery > 1)
		return KErrCorrupt;
	TBool active = !iAspQuery;
	iSelectors[EAsp] = active && !aActive ? 2 : 0;
	aActive = active;
	return KErrNone;
}

TInt TAudioScript::FindProfile(TSiemensAudio aAudio, TInt aMaskRom, const TAudioProfile*& aProfile) {
	const TAudioProfile& profile = KProfiles[aAudio];
	if (reinterpret_cast<const TAudioScriptHeader*>(profile.iScript)->iMaskRom != aMaskRom)
		return KErrNotSupported;
	aProfile = &profile;
	return KErrNone;
}

TInt TAudioScript::Start(TEntry aEntry, const TAudioProfile& aProfile, TScriptRoute aRoute) {
	TInt r = Start(aEntry, aProfile.iScript, aProfile.iScriptWords);
	iProfile = &aProfile;
	iRoute = aRoute;
	if (aRoute == EMoveSpeakerFilters)
		iIndices[KOutputGroup >> 13] = KFirstMovedSlot;
	return r;
}

TInt TAudioScript::Start(TEntry aEntry, const TUint16* aScript, TInt aWords) {
	iDepth = 0;
	if (!aScript || aEntry < EOpen || aEntry > ESetVolume || aWords <= aEntry)
		return KErrCorrupt;
	iProfile = NULL;
	iRoute = EWholeScript;
	iScript = aScript;
	iScriptWords = aWords;
	iBank = 0;
	iAspQuery = 0;
	memclr(iIndices, sizeof(iIndices));
	return Enter(iScript[aEntry]);
}

TInt TAudioScript::Enter(TInt aPc) {
	if (iDepth == KMaxDepth || aPc >= iScriptWords)
		return KErrCorrupt;
	TUint16 header = iScript[aPc++];
	TInt selector = header >> 9;
	if (selector >= 16)
		return KErrNotSupported;
	TInt value = selector ? iSelectors[selector] : 0;
	if (selector && value >= (header & KCountMask))
		return KErrNotSupported;
	for (TInt i = 0; i < value; ++i) {
		if (aPc >= iScriptWords)
			return KErrCorrupt;
		TUint16 branch = iScript[aPc];
		aPc += (branch >> 10) ? (branch & 0x3ff) : 1;
	}
	if (aPc >= iScriptWords)
		return KErrCorrupt;
	TFrame& frame = iStack[iDepth++];
	frame.iRemaining = iScript[aPc] >> 10;
	frame.iPc = aPc + 1;
	return KErrNone;
}

TBool TScriptMatch::Matches(TScriptRoute aRoute, const TAudioCommand& aCommand) const {
	return (iRoutes & (1u << aRoute)) && iOpcode == aCommand.iOpcode &&
		(iOpcode != EDConfJTab || (aCommand.iArgs[1] & iJobMask) == iJob);
}

TBool TAudioScript::IsUsed(const TAudioCommand& aCommand) const {
	if (!iProfile)
		return ETrue;
	for (TInt i = 0; i < iProfile->iEditCount; ++i) {
		const TScriptEdit& edit = iProfile->iEdits[i];
		if (edit.iAction == ESkip && edit.iMatch.Matches(iRoute, aCommand))
			return EFalse;
	}
	if (!(KPartialRoutes & (1u << iRoute)))
		return ETrue;
	for (TUint i = 0; i < sizeof(KPartialCommands) / sizeof(TScriptMatch); ++i) {
		if (KPartialCommands[i].Matches(iRoute, aCommand))
			return ETrue;
	}
	return EFalse;
}

void TAudioScript::Edit(TAudioCommand& aCommand) const {
	TUint16* args = aCommand.iArgs;
	for (TInt i = 0; iProfile && i < iProfile->iEditCount; ++i) {
		const TScriptEdit& edit = iProfile->iEdits[i];
		if (!edit.iMatch.Matches(iRoute, aCommand))
			continue;
		switch (edit.iAction) {
			case ESkip:
				break;
			case ESetArgument:
				args[edit.iArgument] = edit.iValue;
				break;
			case ESetJob:
				args[1] = (args[1] & ~KJobNumber) | edit.iValue;
				break;
			case EMuteTone:
				args[0] = 9;
				args[2] = iToneLevel;
				memclr(args + 3, 7 * sizeof(TUint16));
				aCommand.iCount = 10;
				break;
		}
	}
}

TInt TAudioScript::Decode(TFrame& aFrame, TAudioCommand& aCommand) {
	TInt& pc = aFrame.iPc;
	if (pc >= iScriptWords)
		return KErrCorrupt;
	TUint16 word = iScript[pc++];
	TBool packed = word & KPacked;
	TBool absolute = word & KAbsolute;
	TInt count = word & KCountMask;
	TInt words = packed ? (count + 1) / 2 : count;
	TInt fixed = pc;
	if (pc + words > iScriptWords)
		return KErrCorrupt;
	pc += words;
	TInt variable = fixed + 1;
	TUint32 mask = 0;
	if ((word >> 9) == ECallFunT) {
		if (!words)
			return KErrCorrupt;
		fixed = iScript[fixed];
		if (fixed + 3 > iScriptWords)
			return KErrCorrupt;
		mask = (TUint32(iScript[fixed]) << 16) | iScript[fixed + 1];
		word = iScript[fixed + 2];
		fixed += 3;
		count = word & KCountMask;
	}
	if (count > 26)
		return KErrCorrupt;
	aCommand.iOpcode = TAudioOpcode(word >> 9);
	aCommand.iCount = count;
	TUint16* args = aCommand.iArgs;
	for (TInt i = 0; i < count; ++i) {
		TBool overrideArg = mask & (1u << i);
		TInt& source = overrideArg ? variable : fixed;
		if (source >= iScriptWords || (overrideArg && source >= pc))
			return KErrCorrupt;
		TUint16 data = iScript[source];
		if (packed) {
			args[i] = (i & 1) ? (data & 0xff) : (data >> 8);
			if (i & 1)
				++source;
		} else {
			args[i] = data;
			++source;
		}
	}
	switch (aCommand.iOpcode) {
		case EDSetScal: {
			if (count != 1 || args[0] > 1)
				return KErrCorrupt;
			TInt index = 4 + args[0] * 6;
			args[0] = iScript[index];
			args[1] = iScript[index + 1];
			aCommand.iCount = 2;
			break;
		}
		case EJTabReset:
			if (count != 1)
				return KErrCorrupt;
			memclr(iIndices, sizeof(iIndices));
			aCommand.iOpcode = EDConfJTab;
			args[1] = args[0];
			args[0] = 1;
			aCommand.iCount = 2;
			break;
		case EJTabBank:
			if (count != 1 || args[0] > 1)
				return KErrCorrupt;
			iBank = args[0] << 7;
			break;
		case EDConfJTab: {
			if (!count)
				return KErrCorrupt;
			TInt group = args[0] >> 13;
			for (TInt i = count; i > 0; --i)
				args[i] = args[i - 1];
			args[0] = absolute ? -count : count;
			args[1] += iBank;
			if (!absolute && IsUsed(aCommand)) {
				args[1] += iIndices[group];
				iIndices[group] += 0x100;
			}
			++aCommand.iCount;
			break;
		}
		default:
			break;
	}
	return KErrNone;
}

TInt TAudioScript::Next(TAudioCommand& aCommand) {
	while (iDepth) {
		TFrame& frame = iStack[iDepth - 1];
		if (!frame.iRemaining) {
			--iDepth;
			continue;
		}
		--frame.iRemaining;
		TInt r = Decode(frame, aCommand);
		if (r != KErrNone)
			return r;
		switch (aCommand.iOpcode) {
			case ECallSubC:
				if (aCommand.iCount != 1)
					return KErrCorrupt;
				r = Enter(aCommand.iArgs[0]);
				if (r != KErrNone)
					return r;
				break;
			case ENoCmd:
				frame.iRemaining = 0;
				break;
			case EJTabBank:
				break;
			case EAspQuery:
				if (aCommand.iCount != 1)
					return KErrCorrupt;
				iAspQuery = aCommand.iArgs[0];
				break;
			case EAudioExit:
				return KErrNotSupported;
			default:
				if (!IsUsed(aCommand))
					break;
				if (aCommand.iOpcode == EDSetLevels)
					iToneLevel = aCommand.iArgs[0];
				Edit(aCommand);
				return KErrNone;
		}
	}
	return KErrEof;
}

// Q30 Taylor coefficients for sin(pi*x/2) on one quadrant.
static TInt QuarterSine(TInt aX) {
	static const TInt KCoefficients[] = { 1686629713, -693598668, 85569306, -5026995, 172272, -3864, 61 };
	TInt square = (TInt64(aX) * aX) >> 30;
	TInt value = KCoefficients[6];
	for (TInt i = 5; i >= 0; --i)
		value = KCoefficients[i] + ((TInt64(value) * square) >> 30);
	return (TInt64(value) * aX) >> 30;
}

TInt TToneRoute::Encode(TUint16 aSelector, TInt aFirst, TInt aSecond, TInt aThird, TUint16 (&aWords)[10]) const {
	if (!iRate)
		return KErrNotReady;
	aWords[0] = TUint16(-9);
	aWords[1] = aSelector;
	aWords[2] = iLevel;
	aWords[3] = iInput;
	// EL71 A0510426 uses 25 percent per step. Simba requests step two.
	const TInt KToneStep = 2;
	TInt frequencies[] = { aFirst, aSecond, aThird };
	TInt count = 0;
	for (TInt i = 0; i < 3; ++i) {
		TInt hz = frequencies[i];
		if (!hz)
			continue;
		if (hz < 51 || hz >= 4000 || hz * 2 >= iRate)
			return KErrArgument;
		TBool negative = hz * 4 > iRate;
		TInt numerator = negative ? 2 * iRate - 4 * hz : 4 * hz;
		TUint32 scaled = TUint32(numerator) << 15;
		TInt x = ((scaled / iRate) << 15) + (((scaled % iRate) << 15) / iRate);
		TInt cosine = (TInt64(32767) * QuarterSine((1 << 30) - x)) >> 30;
		// P:E1F2..E1FB counts one oscillator plus the nonzero second and third cosines.
		TInt slot = count;
		if (!cosine && count) {
			if (aWords[4]) {
				aWords[4 + count] = aWords[4];
				aWords[7 + count] = aWords[7];
				slot = 0;
			} else {
				cosine = 1;
			}
		}
		aWords[4 + slot] = negative ? -cosine : cosine;
		aWords[7 + slot] = (TInt64(32767) * KToneStep * QuarterSine(x)) >> 32;
		++count;
	}
	for (; count < 3; ++count) {
		aWords[4 + count] = 0;
		aWords[7 + count] = 0;
	}
	return KErrNone;
}
