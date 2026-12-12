#include "isi.h"
#include "tone.h"

const TInt KRate = 48000;
const TInt KSequenceOffset = EIsiData + 30;
const TInt KEnd = 0x0b;
const TInt KDrainBlocks = 13;

static TInt Sine(TInt& aPhase, TInt aFrequency) {
	static const TInt16 KQuarter[] = {
		0, 101, 201, 301, 401, 501, 601, 700, 799, 897, 995, 1092,
		1189, 1285, 1380, 1474, 1567, 1660, 1751, 1842, 1931, 2019, 2106, 2191,
		2276, 2359, 2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035, 3102,
		3166, 3229, 3290, 3349, 3406, 3461, 3513, 3564, 3612, 3659, 3703, 3745,
		3784, 3822, 3857, 3889, 3920, 3948, 3973, 3996, 4017, 4036, 4052, 4065,
		4076, 4085, 4091, 4095, 4096
	};
	TInt index = aPhase * 256 / KRate;
	aPhase += aFrequency;
	if (aPhase >= KRate)
		aPhase -= KRate;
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

TBool TTone::Start(const TIsiFrame& aRequest) {
	if (IsActive() || aRequest.iLength < KSequenceOffset + 5)
		return EFalse;
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = ((data[26] << 8) | data[27]) - 1;
	if (length < 5 || length > aRequest.iLength - KSequenceOffset)
		return EFalse;
	const TUint8* code = aRequest.iData + KSequenceOffset;
	if (data[0] || data[1] != 2 || data[28] != 1 || code[0] != 0x11 || !code[1])
		return EFalse;
	iUnit = code[1] * (KRate / 1000);
	iPosition = 2;
	if (code[length - 1] != KEnd)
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
	} else if (length == 5 && code[2] == 0x76 && code[3]) {
		iFrequency[0] = 1000;
		iFrequency[1] = 0;
	} else {
		TInt pos = code[2] == 0x0a ? 4 : 2;
		TBool dual = data[29] == 0x13;
		if (length != pos + (dual ? 12 : 8) || code[pos] != 0x12)
			return EFalse;
		++pos;
		iFrequency[0] = code[pos] | (code[pos + 1] << 8);
		iFrequency[1] = code[pos + 2] | (code[pos + 3] << 8);
		if (!iFrequency[0] || iFrequency[0] >= KRate / 2 || iFrequency[1] >= KRate / 2)
			return EFalse;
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
	iRemaining = 0;
	iTail = 0;
	return ETrue;
}

TBool TTone::Next() {
	const TUint8* code = iRequest.iData + KSequenceOffset + iPosition;
	if (code[0] == KEnd || code[0] == 0x10)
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
		iRemaining = code[1] ? code[1] * iUnit : -1;
		iPosition += 2;
	}
	return ETrue;
}

void TTone::Mix(TUint16* aBuffer, TInt aWords) {
	if (!IsiRouter::IsAttached(iRequest)) {
		Stop(EFalse);
		return;
	}
	for (TInt i = 0; i < aWords; i += 2) {
		if (!iRemaining && !Next()) {
			if (++iTail == KDrainBlocks)
				Stop(ETrue);
			return;
		}
		TInt sample = Sine(iPhase[0], iFrequency[0]) + Sine(iPhase[1], iFrequency[1]);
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
