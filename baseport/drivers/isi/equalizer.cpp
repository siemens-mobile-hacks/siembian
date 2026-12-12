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
		gains[i] = gain - KUnity;
	}
	iEnabled = EFalse;
	for (TInt i = 0; i < KBands; ++i) {
		if (!gains[i])
			memclr(&iBands[i], sizeof(TBand));
		else
			iEnabled = ETrue;
		iBands[i].iGain = gains[i];
	}
	return ETrue;
}

void TMdaifEqualizer::Reset() {
	memclr(iBands, sizeof(iBands));
	iEnabled = EFalse;
}

static TInt Clip(TInt aValue) {
	return Max(-32768, Min(32767, aValue));
}

void TMdaifEqualizer::Process(TUint16* aBuffer, TInt aWords) {
	if (!iEnabled)
		return;
	struct TCoefficients {
		TInt iA1;
		TInt iA2;
		TInt iA3;
	};
	static const TCoefficients KCoefficients[KBands] = {
		{16320, 64, 0},
		{16137, 243, 4},
		{15410, 919, 55},
		{12625, 3031, 728},
		{4094, 5336, 6954}
	};
	for (TInt i = 0; i < aWords; ++i) {
		TInt channel = i & 1;
		TInt input = TInt16(aBuffer[i]);
		TInt output = input;
		for (TInt j = 0; j < KBands; ++j) {
			TBand& band = iBands[j];
			if (!band.iGain)
				continue;
			const TCoefficients& c = KCoefficients[j];
			TInt& bp = band.iBandPass[channel];
			TInt& lp = band.iLowPass[channel];
			TInt delta = input - lp;
			TInt pass = (c.iA1 * bp + c.iA2 * delta + 8192) >> 14;
			lp = Clip(lp + ((c.iA2 * bp + c.iA3 * delta + 4096) >> 13));
			bp = Clip(2 * pass - bp);
			output += (band.iGain * pass) >> 12;
		}
		aBuffer[i] = Clip(output);
	}
}
