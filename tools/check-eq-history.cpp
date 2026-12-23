#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "split_history.h"

static void RenderSections(TUint16* aBuffer, int aWords, const TSplitEq& aFit) {
	for (auto &c : aFit.iWords) {
		for (int channel = 0; channel < 2; ++channel) {
			int u1 = 0, u2 = 0, y1 = 0, y2 = 0;
			for (int i = channel; i < aWords; i += 2) {
				int u = (int16_t(aBuffer[i]) * c[0] + 4096) >> 13;
				int64_t sum = c[5] * int64_t(u) + 2LL * c[1] * u1 - 2LL * c[2] * y1 +
					int64_t(c[3]) * u2 - int64_t(c[4]) * y2;
				int y = (sum + 16384) >> 15;
				aBuffer[i] = y;
				u2 = u1;
				u1 = u;
				y2 = y1;
				y1 = y;
			}
		}
	}
}

static int CheckTransitions(const TMdaifEqualizer& aInitial, const TSplitEq& aInitialFit, TUint8* aEffects) {
	const int words = TSplitHistory::KWords;
	uint32_t seed = 42;
	int peak[2] = {};
	for (int profile = 0; profile < 3125; ++profile) {
		auto reference = aInitial;
		auto split = aInitial;
		TSplitHistory history;
		TUint16 pcm[2 * words], expected[2 * words];
		for (int block = 0; block < 7; ++block) {
			int offset = block == 6 ? words : 0;
			for (int i = 0; i < words; ++i) {
				seed = seed * 1664525u + 1013904223u;
				pcm[offset + i] = int((seed >> 8) % 24577) - 12288;
			}
			memcpy(expected + offset, pcm + offset, words * sizeof(TUint16));
			if (block < 5) {
				reference.Process(expected, words);
				history.Process(split, aInitialFit, pcm);
			}
		}
		history.Restore(split);
		const TUint8 levels[] = { 0, 0x40, 0x80, 0xa0, 0xc0 };
		for (int i = 0, g = profile; i < 5; ++i, g /= 5)
			aEffects[301 + 24 * i] = levels[g % 5];
		if (!split.Configure(aEffects, 438) || !reference.Configure(aEffects, 438))
			return 1;
		TInt gains[5];
		split.GetGains(gains);
		TSplitEq fit;
		if (fit.Fit(gains) != KErrNone)
			return 1;
		reference.Process(expected, 2 * words);
		auto next = split;
		if (!history.PrepareTransition(next, fit, pcm))
			return 1;
		history.CommitTransition(split, pcm);
		history.Process(next, fit, pcm + words);
		RenderSections(pcm, 2 * words, fit);
		for (int i = 0; i < 2 * words; ++i) {
			int error = abs(2 * int16_t(pcm[i]) - int16_t(expected[i]));
			peak[i / words] = std::max(peak[i / words], error);
		}
	}
	printf("Maximum PCM16 error at profile change %d, following block %d\n", peak[0], peak[1]);
	return peak[0] > 16 || peak[1] > 64;
}

static bool CheckMediaBands(int rate) {
	const int centers[] = { 100, 450, 1100, 2500, 8000 };
	for (int band = 0; band < 5; ++band) {
		TMdaifEqualizer eq = {};
		TInt gains[] = { 4096, 4096, 4096, 4096, 4096 };
		gains[band] = 2048;
		eq.SetGains(gains);
		double energy = 0;
		double reference = 0;
		for (int frame = 0; frame < rate / 5; ++frame) {
			int input = std::lround(8192 * std::sin(2 * std::acos(-1.0) * centers[band] * frame / rate));
			TUint16 pair[] = { TUint16(input), 0 };
			eq.Process(pair, 2, rate == 44100, true);
			if (pair[1])
				return false;
			if (frame >= rate / 10) {
				energy += TInt16(pair[0]) * TInt16(pair[0]);
				reference += input * input;
			}
		}
		double gain = std::sqrt(energy / reference);
		if (std::abs(gain - 0.5) > 0.004) {
			fprintf(stderr, "Media EQ %d Hz band at %d Hz, gain %.6f\n", centers[band], rate, gain);
			return false;
		}
	}
	printf("Five isolated ARM media bands at %d Hz passed\n", rate);
	return true;
}

int main() {
	if (!CheckMediaBands(44100) || !CheckMediaBands(48000))
		return 1;
	const int words = TSplitHistory::KWords;
	const int profiles[][5] = {
		{ 6, 3, 6, 3, 6 }, { 3, 6, 3, 6, 3 }, { 2, 2, 2, 2, 2 },
		{ 6, 6, 6, 6, 6 }, { 4, 3, 4, 6, 2 }, { 6, 4, 2, 4, 6 }
	};
	int worst = 0;
	uint32_t seed = 42;
	for (auto &profile : profiles) {
		TUint8 effects[438] = {};
		effects[5] = 2;
		effects[7] = 0x32;
		effects[8] = 1;
		effects[9] = 0x94;
		effects[411] = 0x33;
		effects[413] = 0x44;
		for (int i = 0; i < 5; ++i) {
			float gain = profile[i] / 4.0f;
			uint32_t bits;
			memcpy(&bits, &gain, sizeof(bits));
			for (int j = 0; j < 4; ++j)
				effects[300 + 24 * i + j] = bits >> (24 - 8 * j);
		}
		TMdaifEqualizer initial = {};
		if (!initial.Configure(effects, sizeof(effects)))
			return 1;
		TInt gains[5];
		initial.GetGains(gains);
		TSplitEq fit;
		if (fit.Fit(gains) != KErrNone)
			return 1;
		if (&profile == profiles) {
			const TInt16 expected[][16] = {
				{ 32767, -2455, -5885, 4437, 3160, 456, 1734, 1737, 598, 258, 104, -265, -475, -527, -576, -602 },
				{ 32767, -3425, -4508, 5927, 1800, 631, 2484, 1064, 186, 260, -241, -558, -553, -630, -663, -623 }
			};
			TMdaifEqualizer software = {};
			for (int hz : { 48000, 44100, 48000 }) {
				if (!software.Configure(effects, sizeof(effects)))
					return 1;
				bool native = hz == 44100;
				TUint16 impulse[32] = { 32767 };
				software.Process(impulse, 32, native);
				for (int frame = 0; frame < 16; ++frame) {
					if (TInt16(impulse[2 * frame]) != expected[native][frame] || impulse[2 * frame + 1] != 0) {
						fprintf(stderr, "Software EQ impulse mismatch at %d Hz frame %d\n", hz, frame);
						return 1;
					}
				}
				software.Reset();
				TUint16 bypass[] = { 32767, 0, 0, 0 };
				software.Process(bypass, 4, native);
				if (bypass[0] != 32767 || bypass[1] || bypass[2] || bypass[3]) {
					fprintf(stderr, "Software EQ leaked into bypass\n");
					return 1;
				}
			}
			if (CheckTransitions(initial, fit, effects))
				return 1;
		}
		for (int trial = 0; trial < 64; ++trial) {
			auto reference = initial;
			auto split = initial;
			TSplitHistory history;
			TUint16 input[words], expected[words];
			int peak = 0;
			for (int block = 0; block < 12; ++block) {
				for (int i = 0; i < words; ++i) {
					seed = seed * 1664525u + 1013904223u;
					int value = int((seed >> 8) % 24577) - 12288;
					if (block < 9) {
						if (trial % 4 == 1)
							value = (i & 1) ? -12288 : 12288;
						if (trial % 4 == 2)
							value = (((i / 2 + 320 * block) / (trial + 1)) & 1) ? 12288 : -12288;
						if (trial % 4 == 3 && block == 8)
							value = i == words - 1 ? -12288 : 0;
					} else if (block == 9) {
						if (i == trial * 10 + (trial & 1))
							value = (trial & 1) ? -32768 : 32767;
					} else if (block == 10) {
						value = 0;
					}
					input[i] = value;
				}
				memcpy(expected, input, sizeof(input));
				reference.Process(expected, words);
				if (block < 9) {
					history.Process(split, fit, input);
					continue;
				}
				if (block == 9)
					history.Restore(split);
				split.Process(input, words);
				for (int i = 0; i < words; ++i)
					peak = std::max(peak, abs(int16_t(input[i]) - int16_t(expected[i])));
			}
			if (peak > 5) {
				fprintf(stderr, "History trial %d, gains %d %d %d %d %d, PCM error %d\n",
					trial, gains[0], gains[1], gains[2], gains[3], gains[4], peak);
				return 1;
			}
			worst = std::max(worst, peak);
		}
	}
	printf("Peak fallback error %d PCM16 units\n", worst);
}
