#include <e32cmn.h>
#include "audio_script.h"

static const TUint16 KScript[] = {
#include <el71-audio.inc>
};
const TInt KScriptWords = sizeof(KScript) / sizeof(TUint16);
const TInt KCountMask = 0x3f;
const TInt KAbsolute = 0x40;
const TInt KPacked = 0x80;

TInt TAudioScript::Start(TEntry aEntry) {
	iDepth = 0;
	iBank = 0;
	memclr(iIndices, sizeof(iIndices));
	return Enter(KScript[aEntry]);
}

TInt TAudioScript::Enter(TInt aPc) {
	if (iDepth == KMaxDepth || aPc >= KScriptWords)
		return KErrCorrupt;
	TUint16 header = KScript[aPc++];
	TInt selector = header >> 9;
	if (selector >= 16)
		return KErrNotSupported;
	TInt value = selector ? iSelectors[selector] : 0;
	if (selector && value >= (header & KCountMask))
		return KErrNotSupported;
	for (TInt i = 0; i < value; ++i) {
		if (aPc >= KScriptWords)
			return KErrCorrupt;
		TUint16 branch = KScript[aPc];
		aPc += (branch >> 10) ? (branch & 0x3ff) : 1;
	}
	if (aPc >= KScriptWords)
		return KErrCorrupt;
	TFrame& frame = iStack[iDepth++];
	frame.iRemaining = KScript[aPc] >> 10;
	frame.iPc = aPc + 1;
	return KErrNone;
}

TInt TAudioScript::Decode(TFrame& aFrame, TAudioCommand& aCommand) {
	TInt& pc = aFrame.iPc;
	if (pc >= KScriptWords)
		return KErrCorrupt;
	TUint16 word = KScript[pc++];
	TBool packed = word & KPacked;
	TInt count = word & KCountMask;
	TInt words = packed ? (count + 1) / 2 : count;
	TInt fixed = pc;
	if (pc + words > KScriptWords)
		return KErrCorrupt;
	pc += words;
	TInt variable = fixed + 1;
	TUint32 mask = 0;
	if ((word >> 9) == ECallFunT) {
		if (!words)
			return KErrCorrupt;
		fixed = KScript[fixed];
		if (fixed + 3 > KScriptWords)
			return KErrCorrupt;
		mask = (TUint32(KScript[fixed]) << 16) | KScript[fixed + 1];
		word = KScript[fixed + 2];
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
		if (source >= KScriptWords || (overrideArg && source >= pc))
			return KErrCorrupt;
		TUint16 data = KScript[source];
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
			args[0] = KScript[index];
			args[1] = KScript[index + 1];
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
