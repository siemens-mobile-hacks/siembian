#include "tonesequence.h"

enum TToneCode {
	EControl02 = 0x02,
	EKey = 0x04,
	ERepeat = 0x05,
	ERepeatEnd = 0x06,
	EFinish = 0x07,
	EControl0A = 0x0A,
	ETuneEnd = 0x0B,
	EKeys = 0x0F,
	EKeysEnd = 0x10,
	ETimeUnit = 0x11,
	EFrequencies = 0x12,
	EFirstDuration = 0x41,
	ESecondDuration = 0x42,
	ERest = 0x40
};

const TUint8 KTwoTones = 0x13;
const TInt KCodeOffset = 1;
const TInt KBodyOffset = 3;
const TInt KDefaultUnitMs = 10;
const TInt KEndlessRepeat = 0xFF;

static const TUint16 KNoteHz[] = {
	0, 1850, 1000, 675, 900, 1125, 2845, 2880, 2915, 2950, 2990, 3020, 3060, 3110,
	425, 950, 1400, 1800, 350, 440, 480, 620,
	220, 233, 247, 262, 277, 294, 311, 330, 349, 370, 392, 416,
	440, 466, 494, 523, 554, 587, 622, 659, 698, 740, 784, 831,
	880, 932, 988, 1047, 1109, 1175, 1245, 1319, 1397, 1480, 1568, 1661,
	1760, 1865, 1976, 2093, 2217, 2349, 2489, 2637, 2794, 2960, 3136, 3322,
	3520, 3729, 3951
};
const TInt KNoteCount = sizeof(KNoteHz) / sizeof(KNoteHz[0]);

class TNoteWriter {
public:
	TNoteWriter(TToneNote* aNotes, TInt aCapacity, TInt aUnitMs)
		: iCount(0), iNotes(aNotes), iCapacity(aCapacity) {
		SetUnit(aUnitMs);
	}
	void SetUnit(TInt aUnitMs) {
		iUnitMs = aUnitMs ? aUnitMs : KDefaultUnitMs;
	}
	TBool Add(TInt aFirstHz, TInt aSecondHz, TInt aUnits) {
		if (iCount == iCapacity)
			return EFalse;
		TToneNote& note = iNotes[iCount++];
		note.iFirstHz = aFirstHz;
		note.iSecondHz = aSecondHz;
		note.iDurationMs = aUnits ? aUnits * iUnitMs : KToneEndless;
		note.iLoopNotes = 0;
		note.iLoopCount = 0;
		return ETrue;
	}
	void Repeat(TInt aFirst, TInt aPasses) {
		if (aPasses == 1)
			return;
		TToneNote& last = iNotes[iCount - 1];
		last.iLoopNotes = iCount - aFirst;
		last.iLoopCount = aPasses == KEndlessRepeat ? KToneLoopEndless : aPasses - 1;
	}
	TInt iCount;
private:
	TToneNote* iNotes;
	TInt iCapacity;
	TInt iUnitMs;
};

TBool ToneSequence::FindKey(TUint aKey, TInt& aFirstHz, TInt& aSecondHz) {
	static const TUint16 KRows[] = { 697, 770, 852, 941 };
	static const TUint16 KColumns[] = { 1209, 1336, 1477, 1633 };
	_LIT8(KKeys, "123A456B789C*0#D");
	TInt key = KKeys().Locate(aKey);
	if (key < 0)
		return EFalse;
	aFirstHz = KRows[key / 4];
	aSecondHz = KColumns[key % 4];
	return ETrue;
}

static TBool AddKey(TNoteWriter& aNotes, TUint8 aKey, TInt aUnits) {
	TInt first = 0;
	TInt second = 0;
	if (aKey && !ToneSequence::FindKey(aKey, first, second))
		return EFalse;
	return aNotes.Add(first, second, aUnits);
}

static TBool DecodeKeys(TNoteWriter& aNotes, const TDesC8& aCodes) {
	TInt length = aCodes.Length() - 1;
	if (length < 0 || length % 3 || aCodes[length] != EKeysEnd)
		return EFalse;
	for (TInt i = 0; i < length; i += 3) {
		if (aCodes[i] != EKey || !AddKey(aNotes, aCodes[i + 1], aCodes[i + 2]))
			return EFalse;
	}
	return ETrue;
}

static TBool DecodeFrequencies(TNoteWriter& aNotes, const TDesC8& aCodes, TBool aTwoTones) {
	if (aCodes.Length() != (aTwoTones ? 11 : 7) || aCodes[0] != EFrequencies)
		return EFalse;
	TInt first = aCodes[1] | (aCodes[2] << 8);
	TInt second = aCodes[3] | (aCodes[4] << 8);
	if (!first || (second != 0) != aTwoTones)
		return EFalse;
	if (!aTwoTones)
		return aCodes[5] == EFirstDuration && aNotes.Add(first, 0, aCodes[6]);
	if (aCodes[7] != EFirstDuration || aCodes[9] != ESecondDuration || aCodes[8] != aCodes[10])
		return EFalse;
	return aNotes.Add(first, second, aCodes[10]);
}

static TBool DecodeNotes(TNoteWriter& aNotes, const TDesC8& aCodes) {
	TInt loopStart = KErrNotFound;
	TInt passes = 0;
	for (TInt pos = 0; pos < aCodes.Length();) {
		TInt code = aCodes[pos++];
		if (code == ERepeatEnd) {
			if (loopStart < 0 || aNotes.iCount == loopStart)
				return EFalse;
			aNotes.Repeat(loopStart, passes);
			loopStart = KErrNotFound;
			continue;
		}
		if (code == EFinish)
			return pos == aCodes.Length() && loopStart < 0;
		if (pos == aCodes.Length())
			return EFalse;
		TInt argument = aCodes[pos++];
		switch (code) {
			case ERepeat:
				if (loopStart >= 0 || !argument)
					return EFalse;
				loopStart = aNotes.iCount;
				passes = argument;
				break;
			case EControl02:
				if (argument != 0xFC)
					return EFalse;
				break;
			case EControl0A:
				if (argument != 0x80 && argument != 0x7F)
					return EFalse;
				break;
			case ETimeUnit:
				aNotes.SetUnit(argument);
				break;
			default:
				if (code < ERest || code - ERest >= KNoteCount || !aNotes.Add(KNoteHz[code - ERest], 0, argument))
					return EFalse;
				break;
		}
	}
	return loopStart < 0;
}

TBool ToneSequence::HasNotes(const TDesC8& aSequence) {
	if (aSequence.Length() <= KBodyOffset)
		return EFalse;
	TInt code = aSequence[KBodyOffset];
	return code >= ERest || code == ERepeat || code == EControl02;
}

TInt ToneSequence::Decode(const TDesC8& aSequence, TToneNote* aNotes, TInt aCapacity) {
	const TInt KMinLength = 6;
	TInt end = aSequence.Length() - 1;
	if (end + 1 < KMinLength || aSequence[KCodeOffset] != ETimeUnit || aSequence[end] != ETuneEnd)
		return KErrArgument;
	TNoteWriter notes(aNotes, aCapacity, aSequence[KCodeOffset + 1]);
	TPtrC8 body(aSequence.Mid(KBodyOffset, end - KBodyOffset));
	TBool valid;
	if (body[0] == EKeys) {
		valid = DecodeKeys(notes, body.Mid(1));
	} else if (HasNotes(aSequence)) {
		valid = !aSequence[0] && DecodeNotes(notes, body);
	} else {
		TInt prefix = body[0] == EControl0A ? 2 : 0;
		valid = body.Length() > prefix && DecodeFrequencies(notes, body.Mid(prefix), aSequence[0] == KTwoTones);
	}
	return valid && notes.iCount ? notes.iCount : KErrArgument;
}
