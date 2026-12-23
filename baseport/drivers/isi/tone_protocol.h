#ifndef SIMBA_TONE_PROTOCOL_H
#define SIMBA_TONE_PROTOCOL_H

const TUint8 KResourceTone = 0x77;

enum TToneMessage {
	ETonePlayReq = 1,
	ETonePlayResp = 2,
	EToneStopReq = 7,
	EToneStopResp = 8,
	EToneEnded = 9,
	ESimbaTonePlay = 0x80,
	ESimbaToneVolume = 0x81
};

const TInt KSimbaToneChannel = 60;
const TInt KSimbaToneMaxVolume = 10;

enum TTuneCode {
	EControl02 = 0x02,
	ERepeat = 0x05,
	ERepeatEnd = 0x06,
	EFinish = 0x07,
	EControl0A = 0x0a,
	ETuneEnd = 0x0b,
	ETimeUnit = 0x11,
	ERest = 0x40
};

inline TBool IsFiniteToneSequence(const TUint8* aCode, TInt aLength) {
	if (aLength < 5)
		return EFalse;
	if (aCode[2] == 0x0f) {
		for (TInt pos = 5; pos < aLength - 2; pos += 3)
			if (!aCode[pos])
				return EFalse;
		return ETrue;
	}
	if (aCode[2] == 0x12 || aCode[2] == EControl0A)
		return aCode[aLength - 2] != 0;
	for (TInt pos = 2; pos < aLength - 1;) {
		TUint8 op = aCode[pos++];
		if (op == EFinish)
			break;
		if (op == ERepeatEnd)
			continue;
		TUint8 arg = aCode[pos++];
		if ((op == ERepeat && arg == 255) || (op >= ERest && !arg))
			return EFalse;
	}
	return ETrue;
}

#endif
