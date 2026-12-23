#include <e32cmn.h>
#include "equalizer.h"

const TInt KUnity = 1 << 12;

static TInt Level(const TUint8* aValue) {
	TUint32 bits = (TUint32(aValue[0]) << 24) | (aValue[1] << 16) | (aValue[2] << 8) | aValue[3];
	if (bits < 0x3e000000 || bits > 0x40800000)
		return KErrArgument;
	TInt exponent = (bits >> 23) - 127;
	return ((bits & 0x7fffff) | 0x800000) >> (11 - exponent);
}

TBool TMdaifEqualizer::Configure(const TUint8* aData, TInt aLength) {
	if (aLength < 10)
		return EFalse;
	if (aLength == 10 && !aData[4] && !aData[5]) {
		Reset();
		return ETrue;
	}
	const TInt KGainOffset = 300;
	const TInt KBandStride = 24;
	if (aLength != 438 || aData[4] || aData[5] != 2 || aData[6] || aData[7] != 0x32 ||
			aData[8] != 1 || aData[9] != 0x94 || aData[410] || aData[411] != 0x33 ||
			aData[412] || aData[413] != 0x44)
		return EFalse;
	TInt gains[KBands];
	for (TInt i = 0; i < KBands; ++i) {
		TInt gain = Level(aData + KGainOffset + i * KBandStride);
		if (gain < 0)
			return EFalse;
		gains[i] = gain;
	}
	SetGains(gains);
	return ETrue;
}

void TMdaifEqualizer::SetGains(const TInt (&aGainQ12)[5]) {
	iEnabled = EFalse;
	for (TInt i = 0; i < KBands; ++i) {
		if (aGainQ12[i] == KUnity)
			memclr(&iBands[i], sizeof(TBand));
		else
			iEnabled = ETrue;
		iBands[i].iGain = aGainQ12[i] - KUnity;
	}
}

void TMdaifEqualizer::LoadHistory(const TUint16 (&aPass)[10], const TUint16 (&aLow)[10]) {
	for (TInt c = 0; c < 2; ++c) {
		for (TInt i = 0; i < KBands; ++i) {
			TBand& band = iBands[i];
			band.iBandPass[c] = band.iGain ? TInt16(aPass[c * KBands + i]) : 0;
			band.iLowPass[c] = band.iGain ? TInt16(aLow[c * KBands + i]) : 0;
		}
	}
}

void TMdaifEqualizer::SaveHistory(TUint16 (&aPass)[10], TUint16 (&aLow)[10]) const {
	for (TInt c = 0; c < 2; ++c) {
		for (TInt i = 0; i < KBands; ++i) {
			aPass[c * KBands + i] = iBands[i].iBandPass[c];
			aLow[c * KBands + i] = iBands[i].iLowPass[c];
		}
	}
}

void TMdaifEqualizer::Reset() {
	memclr(iBands, sizeof(iBands));
	iEnabled = EFalse;
}

void TMdaifEqualizer::GetGains(TInt (&aGainQ12)[5]) const {
	for (TInt i = 0; i < KBands; ++i)
		aGainQ12[i] = iBands[i].iGain + KUnity;
}

static TInt Clip(TInt aValue) {
	return Max(-32768, Min(32767, aValue));
}

inline TInt TMdaifEqualizer::TBand::Advance(TInt aIndex, TInt aChannel, TInt aInput) {
	struct TCoefficients {
		TInt iA1;
		TInt iA2;
		TInt iA3;
	};
	static const TCoefficients KCoefficients[4 * KBands] = {
		{16320, 64, 0},
		{16137, 243, 4},
		{15410, 919, 55},
		{12625, 3031, 728},
		{4094, 5336, 6954},
		{16314, 70, 0},
		{16116, 264, 4},
		{15325, 995, 65},
		{12310, 3228, 846},
		{3313, 5129, 7942},
		{16277, 107, 1},
		{15902, 468, 14},
		{15208, 1097, 79},
		{13741, 2269, 375},
		{8575, 4951, 2858},
		{16267, 116, 1},
		{15859, 509, 16},
		{15105, 1186, 93},
		{13514, 2432, 438},
		{7986, 5118, 3280}
	};
	const TCoefficients& c = KCoefficients[aIndex];
	TInt& bp = iBandPass[aChannel];
	TInt& lp = iLowPass[aChannel];
	TInt delta = aInput - lp;
	TInt pass = (c.iA1 * bp + c.iA2 * delta + 8192) >> 14;
	lp = Clip(lp + ((c.iA2 * bp + c.iA3 * delta + 4096) >> 13));
	bp = Clip(2 * pass - bp);
	return pass;
}

void TMdaifEqualizer::Process(TUint16* aBuffer, TInt aWords, TBool aRate44, TBool aMedia) {
	if (!iEnabled)
		return;
	TInt base = (aMedia ? 2 * KBands : 0) + (aRate44 ? KBands : 0);
	for (TInt i = 0; i < aWords; ++i) {
		TInt channel = i & 1;
		TInt input = TInt16(aBuffer[i]);
		TInt output = input;
		for (TInt j = 0; j < KBands; ++j) {
			TBand& band = iBands[j];
			if (!band.iGain)
				continue;
			TInt pass = band.Advance(base + j, channel, input);
			output += (band.iGain * pass) >> 12;
		}
		aBuffer[i] = Clip(output);
	}
}

void TMdaifEqualizer::ProcessResidual(
	TUint16* aBuffer,
	TInt aWords,
	const TInt* aPass,
	const TInt* aLow,
	TBool aHalf
) {
	for (TInt i = 0; i < aWords; ++i) {
		TInt input = TInt16(aBuffer[i]);
		TInt channel = i & 1;
		TInt correction = 0;
		for (TInt j = 0; j < 2; ++j) {
			TBand& band = iBands[j];
			if (!aPass[j] && !aLow[j])
				continue;
			TInt low = band.iLowPass[channel];
			TInt pass = band.Advance(j, channel, input);
			correction += aPass[j] * pass + aLow[j] * low;
		}
		TInt output = input + ((correction + 8192) >> 14);
		aBuffer[i] = Clip(aHalf ? output >> 1 : output);
	}
}
