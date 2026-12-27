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

struct TAudioScriptWords {
	const TUint16* iWords;
	TInt iCount;
};

// By TModel. Both headers list the EL71, whose own script comes first.
static const TAudioScriptWords KScripts[] = {
	{ KEl71Script, sizeof(KEl71Script) / sizeof(TUint16) },
	{ KE71Script, sizeof(KE71Script) / sizeof(TUint16) }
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
TInt TAudioScript::SelectE71Asp(TBool& aActive) {
	iSelectors[EAsp] = 2;
	TInt r = Start(ESetVolume, EE71);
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

TInt TAudioScript::FindModel(TInt aHwid, TInt aMaskRom, TModel& aModel) {
	for (TUint i = 0; i < sizeof(KScripts) / sizeof(KScripts[0]); ++i) {
		const TAudioScriptHeader& header = *reinterpret_cast<const TAudioScriptHeader*>(KScripts[i].iWords);
		if (header.iMaskRom == aMaskRom && (header.iHwids[0] == aHwid || header.iHwids[1] == aHwid)) {
			aModel = static_cast<TModel>(i);
			return KErrNone;
		}
	}
	return KErrNotSupported;
}

TInt TAudioScript::Start(TEntry aEntry, TModel aModel) {
	return Start(aEntry, KScripts[aModel].iWords, KScripts[aModel].iCount);
}

TInt TAudioScript::Start(TEntry aEntry, const TUint16* aScript, TInt aWords) {
	iDepth = 0;
	if (!aScript || aEntry < EOpen || aEntry > ESetVolume || aWords <= aEntry)
		return KErrCorrupt;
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
			if (!absolute) {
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
