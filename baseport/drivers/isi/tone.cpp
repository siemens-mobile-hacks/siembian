#include <pmb8876_dsp.h>
#include "isi.h"
#include "tone.h"

const TInt KSequenceOffset = EIsiData + 30;
const TInt KDefaultUnitMs = 10;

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
const TInt KDrainBlocks = 13;

static TInt Sine(TInt& aPhase, TInt aFrequency, TInt aRateHz) {
	static const TInt16 KQuarter[] = {
		0, 101, 201, 301, 401, 501, 601, 700, 799, 897, 995, 1092,
		1189, 1285, 1380, 1474, 1567, 1660, 1751, 1842, 1931, 2019, 2106, 2191,
		2276, 2359, 2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035, 3102,
		3166, 3229, 3290, 3349, 3406, 3461, 3513, 3564, 3612, 3659, 3703, 3745,
		3784, 3822, 3857, 3889, 3920, 3948, 3973, 3996, 4017, 4036, 4052, 4065,
		4076, 4085, 4091, 4095, 4096
	};
	TInt index = aRateHz == 44100 ? aPhase * 256 / 44100 : aPhase * 256 / 48000;
	aPhase += aFrequency;
	if (aPhase >= aRateHz)
		aPhase -= aRateHz;
	TInt offset = index & 63;
	TInt sample = KQuarter[(index & 64) ? 64 - offset : offset];
	return (index & 128) ? -sample : sample;
}

static TBool Dtmf(TUint8 aDigit, TInt* aFrequency) {
	static const TInt KRows[] = { 697, 770, 852, 941 };
	static const TInt KColumns[] = { 1209, 1336, 1477, 1633 };
	_LIT8(KKeys, "123A456B789C*0#D");
	TInt key = KKeys().Locate(aDigit);
	if (key < 0)
		return EFalse;
	aFrequency[0] = KRows[key / 4];
	aFrequency[1] = KColumns[key % 4];
	return ETrue;
}

static TBool ValidateNotes(const TUint8* aCode, TInt aLength) {
	TInt notes = 0;
	TInt loop = -1;
	for (TInt pos = 0; pos < aLength;) {
		TInt op = aCode[pos++];
		if (op == ERepeatEnd) {
			if (loop < 0 || notes == loop)
				return EFalse;
			loop = -1;
			continue;
		}
		if (op == EFinish)
			return pos == aLength && loop < 0 && notes > 0;
		if (pos == aLength)
			return EFalse;
		TInt arg = aCode[pos++];
		if (op == ERepeat) {
			if (loop >= 0 || !arg)
				return EFalse;
			loop = notes;
		} else if (op == EControl02) {
			if (arg != 0xfc)
				return EFalse;
		} else if (op == EControl0A) {
			if (arg != 0x80 && arg != 0x7f)
				return EFalse;
		} else if (op != ETimeUnit) {
			if (op < ERest || op - ERest >= KNoteCount)
				return EFalse;
			++notes;
		}
	}
	return loop < 0 && notes > 0;
}

TBool TTone::Start(const TIsiFrame& aRequest, TInt aRateHz) {
	if (IsActive() || aRequest.iLength < KSequenceOffset + 5)
		return EFalse;
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = ((data[26] << 8) | data[27]) - 1;
	if (length < 5 || length > aRequest.iLength - KSequenceOffset)
		return EFalse;
	const TUint8* code = aRequest.iData + KSequenceOffset;
	TBool simba = aRequest.iData[EIsiMessage] == ESimbaTonePlay;
	if (simba && aRequest.iData[EIsiSenderObject] != KSimbaToneChannel)
		return EFalse;
	if (data[0] > (simba ? KSimbaToneMaxVolume : 0) || data[1] != 2 || data[28] != 1 || code[0] != ETimeUnit)
		return EFalse;
	iUnit = code[1] ? code[1] : KDefaultUnitMs;
	iPreset = EFalse;
	iSoftware = EFalse;
	iPosition = 2;
	if (code[length - 1] != ETuneEnd)
		return EFalse;
	if (code[2] == 0x0f) {
		if (length < 8 || code[length - 2] != 0x10)
			return EFalse;
		for (TInt pos = 3; pos < length - 2; pos += 3) {
			if (pos + 3 > length - 2 || code[pos] != 4)
				return EFalse;
			if (code[pos + 1] && !Dtmf(code[pos + 1], iFrequency))
				return EFalse;
		}
		iPosition = 3;
	} else if (code[2] >= ERest || code[2] == ERepeat || code[2] == EControl02) {
		if (data[29] || data[9] || data[10])
			return EFalse;
		if (!ValidateNotes(code + 2, length - 3))
			return EFalse;
		iPreset = ETrue;
	} else {
		TInt pos = code[2] == EControl0A ? 4 : 2;
		TBool dual = data[29] == 0x13;
		if (length != pos + (dual ? 12 : 8) || code[pos] != 0x12)
			return EFalse;
		++pos;
		iFrequency[0] = code[pos] | (code[pos + 1] << 8);
		iFrequency[1] = code[pos + 2] | (code[pos + 3] << 8);
		if (!iFrequency[0] || iFrequency[0] >= aRateHz / 2 || iFrequency[1] >= aRateHz / 2)
			return EFalse;
		for (TInt i = 0; i < 2; ++i) {
			if (iFrequency[i] && (iFrequency[i] < 51 || iFrequency[i] >= 4000))
				iSoftware = ETrue;
		}
		if (dual) {
			if (!iFrequency[1] || code[pos + 6] != 0x41 || code[pos + 8] != 0x42 || code[pos + 7] != code[pos + 9])
				return EFalse;
			iPosition = pos + 8;
		} else {
			if (iFrequency[1] || code[pos + 4] != 0x41)
				return EFalse;
			iPosition = pos + 4;
		}
	}
	iRequest.iSenderSession = aRequest.iSenderSession;
	iRequest.iLength = KSequenceOffset + length;
	memcpy(iRequest.iData, aRequest.iData, iRequest.iLength);
	iGainQ15 = 32768;
	if (simba)
		SetVolume(data[0]);
	iRateHz = aRateHz;
	iRemaining = 0;
	iTail = 0;
	return ETrue;
}

TBool TTone::Next() {
	const TUint8* sequence = iRequest.iData + KSequenceOffset;
	if (iPreset) {
		for (;;) {
			TInt op = sequence[iPosition];
			if (op == ERepeat) {
				iRepeats = sequence[iPosition + 1];
				iPosition += 2;
				iRepeatStart = iPosition;
			} else if (op == ERepeatEnd) {
				if (iRepeats != 0xff)
					--iRepeats;
				iPosition = iRepeats ? iRepeatStart : iPosition + 1;
			} else if (op == EControl02 || op == EControl0A) {
				iPosition += 2;
			} else if (op == ETimeUnit) {
				TInt unit = sequence[iPosition + 1];
				iUnit = unit ? unit : KDefaultUnitMs;
				iPosition += 2;
			} else {
				break;
			}
		}
	}
	const TUint8* code = sequence + iPosition;
	if (code[0] == ETuneEnd || code[0] == EFinish || code[0] == 0x10)
		return EFalse;
	iPhase[0] = 0;
	iPhase[1] = 0;
	if (code[0] == 4) {
		iFrequency[0] = 0;
		iFrequency[1] = 0;
		if (code[1])
			Dtmf(code[1], iFrequency);
		iRemaining = code[2] ? code[2] * iUnit : -1;
		iPosition += 3;
	} else {
		if (iPreset) {
			iFrequency[0] = KNoteHz[code[0] - ERest];
			iFrequency[1] = 0;
		}
		iRemaining = code[1] ? code[1] * iUnit : -1;
		iPosition += 2;
	}
	return ETrue;
}

TBool TTone::IsDetached() const {
	return IsActive() && !IsiRouter::IsAttached(iRequest);
}

TBool TTone::UsesPcm() const {
	return IsActive() && iSoftware;
}

void TTone::SetVolume(TInt aVolume) {
	TInt fullScaleQ15 = iSoftware ? 8192 : 32768;
	iGainQ15 = aVolume * fullScaleQ15 / KSimbaToneMaxVolume;
}

TInt TTone::Apply() const {
	return Pmb8876Dsp::SetTone(iFrequency[0], iFrequency[1], 0, iGainQ15);
}

TInt TTone::DurationMs() const {
	return iRemaining;
}

void TTone::Mix(TUint16* aBuffer, TInt aWords) {
	if (!IsiRouter::IsAttached(iRequest)) {
		Stop(EFalse);
		return;
	}
	for (TInt i = 0; i < aWords; i += 2) {
		if (!iRemaining && Next() && iRemaining > 0)
			iRemaining = (iRemaining * (iRateHz / 100) + 5) / 10;
		if (!iRemaining) {
			if (++iTail == KDrainBlocks)
				Stop(ETrue);
			return;
		}
		TInt sample = Sine(iPhase[0], iFrequency[0], iRateHz) + Sine(iPhase[1], iFrequency[1], iRateHz);
		sample = (sample * iGainQ15) >> 15;
		for (TInt channel = 0; channel < 2; ++channel) {
			TInt value = TInt16(aBuffer[i + channel]) + sample;
			aBuffer[i + channel] = Max(-32768, Min(32767, value));
		}
		if (iRemaining > 0)
			--iRemaining;
	}
}

void TTone::Stop(TBool aNotify) {
	if (aNotify && IsActive()) {
		TBuf8<2> data;
		data.FillZ(2);
		IsiRouter::Reply(iRequest, EToneEnded, data);
	}
	iRequest.iSenderSession = 0;
}

TBool TTone::IsActive() const {
	return iRequest.iSenderSession != 0;
}

TBool TTone::IsOwner(const TIsiFrame& aRequest) const {
	return iRequest.iSenderSession == aRequest.iSenderSession;
}
