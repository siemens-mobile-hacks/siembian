#ifndef SIMBA_DEVSOUND_PCM_H
#define SIMBA_DEVSOUND_PCM_H

namespace Pcm {

const TInt KInterpolation = 6;
const TInt KTaps = 16;

inline TInt GainQ12(TInt aMillibels) {
	if (aMillibels <= -10000)
		return 0;
	// Q27 multipliers for one millibel, 10^(+/-1/2000).
	TInt64 factor = aMillibels < 0 ? 134063293 : 134372341;
	TInt64 gain = 1 << 27;
	TInt steps = aMillibels < 0 ? -aMillibels : aMillibels;
	while (steps) {
		if (steps & 1)
			gain = (gain * factor + (1 << 26)) >> 27;
		steps >>= 1;
		if (steps)
			factor = (factor * factor + (1 << 26)) >> 27;
	}
	return TInt((gain + (1 << 14)) >> 15);
}

inline void Accumulate(TInt64* aSum, const TInt16* aData, TInt aCount, TInt aGain) {
	for (TInt i = 0; i < aCount; ++i)
		aSum[i] += aData[i] * aGain;
}

inline TInt Pack(TInt64 aValue) {
	TInt sample = TInt((aValue + 8192 - (aValue < 0)) >> 14);
	if (sample < -32768)
		return -32768 * 256;
	if (sample > 32767)
		return 32767 * 256;
	return sample * 256;
}

inline void Interpolate(const TInt64* aSum, TInt aCount, TInt* aHistory, TInt64* aStereo) {
	// Six Hann-windowed sinc phases, unity DC gain in Q14.
	static const TInt16 KCoefficients[KInterpolation][KTaps] = {
		{ 0, 0, 0, 0, 0, 0, 0, 0, 16384, 0, 0, 0, 0, 0, 0, 0 },
		{ 0, 20, -76, 183, -362, 664, -1246, 3046, 15628, -2120, 998, -544, 292, -141, 52, -10 },
		{ -3, 45, -156, 359, -696, 1270, -2429, 6657, 13488, -3160, 1557, -853, 453, -212, 74, -10 },
		{ -7, 68, -211, 466, -890, 1622, -3183, 10326, 10328, -3183, 1622, -890, 466, -211, 68, -7 },
		{ -10, 74, -212, 453, -853, 1557, -3160, 13488, 6657, -2429, 1270, -696, 359, -156, 45, -3 },
		{ -10, 52, -141, 292, -544, 998, -2120, 15627, 3047, -1246, 664, -362, 183, -76, 20, 0 }
	};
	for (TInt i = 0; i < aCount; ++i) {
		for (TInt j = KTaps - 1; j > 0; --j)
			aHistory[j] = aHistory[j - 1];
		aHistory[0] = TInt((aSum[i] + 8192 - (aSum[i] < 0)) >> 14);
		for (TInt phase = 0; phase < KInterpolation; ++phase) {
			TInt64 value = 0;
			for (TInt j = 0; j < KTaps; ++j)
				value += TInt64(aHistory[j]) * KCoefficients[phase][j];
			TInt offset = (i * KInterpolation + phase) * 2;
			aStereo[offset] += value;
			aStereo[offset + 1] += value;
		}
	}
}

}

#endif
