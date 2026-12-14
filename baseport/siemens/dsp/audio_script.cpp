#include <e32cmn.h>
#include "audio_script.h"

static const TUint16 KEl71Script[] = {
#include <el71-audio.inc>
};
static const TUint16 KE71Script[] = {
#include <e71-audio.inc>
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

TInt TAudioScript::Start(TEntry aEntry, TModel aModel) {
	if (aModel == EE71) {
		iScript = KE71Script;
		iScriptWords = sizeof(KE71Script) / sizeof(TUint16);
	} else {
		iScript = KEl71Script;
		iScriptWords = sizeof(KEl71Script) / sizeof(TUint16);
	}
	iDepth = 0;
	iBank = 0;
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
			args[0] = (word & KAbsolute) ? -count : count;
			args[1] += iBank;
			if (!(word & KAbsolute)) {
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
			case EJTabBank:
			case EAudioOp37:
				break;
			case EAudioExit:
				return KErrNotSupported;
			default:
				return KErrNone;
		}
	}
	return KErrEof;
}
