#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>

typedef int TInt;
typedef uint8_t TUint8;
typedef bool TBool;
const bool EFalse = false;
const bool ETrue = true;
#include "../baseport/drivers/isi/tone_protocol.h"

typedef int16_t TInt16;
typedef int32_t TInt32;
typedef int64_t TInt64;
#include "../baseport/drivers/s60devsound/resample.h"

static void CheckRate(int input, int output, const TInt16 (*table)[Pcm::KTaps]) {
	Pcm::TResampler converter = {};
	converter.Configure(input, output, table);
	int offset = 0;
	const double pi = std::acos(-1);
	double cutoff = input > output ? double(output) / input : 1;
	for (int block = 0; block < 20; ++block) {
		TInt16 data[2 * 262];
		int count = converter.InputFrames(240);
		assert(offset + count == (block + 1) * 240 * input / output);
		for (int i = 0; i < count; ++i) {
			data[2 * i] = offset + i == 239 * input / output ? 16384 : 0;
			data[2 * i + 1] = -32768;
		}
		TInt64 mixed[480] = {};
		assert(converter.Mix(mixed, 240, data, count, 2, 16384, 8192) == count);
		offset += count;
		for (int i = 0; i < 240; ++i) {
			double time = (block * 240 + i + 1) * double(input) / output;
			double x = pi * (time - 9 - (239 * input / output));
			double ideal = 0;
			if (std::abs(x) < 8 * pi)
				ideal = (x ? std::sin(x * cutoff) / x : cutoff) * (1 + std::cos(x / 8)) / 2;
			assert(std::abs(mixed[2 * i] / 16384.0 - ideal * 16384) < 10);
			if (time >= 16)
				assert(mixed[2 * i + 1] == -16384 * 16384);
		}
	}
}

static void CheckMembership() {
	const int steps[] = { 160, 320, 80, 320, 80 };
	const int phases[] = { 147, 441, 441, 441, 441 };
	const int begin[] = { 0, 1, 2, 2, 2 };
	const int end[] = { 8, 7, 5, 5, 5 };
	Pcm::TResampler sources[5] = {};
	TInt16 data[5][2400] = {};
	for (int i = 0; i < 5; ++i) {
		sources[i].Configure(steps[i], phases[i], i ? Pcm::KPhases441 : Pcm::KPhases147);
		int frames = (end[i] - begin[i]) * 240 * steps[i] / phases[i];
		for (int j = 0; j < frames; ++j)
			data[i][j] = (j * 761 + i * 307) % 60001 - 30000;
		data[i][frames - 1] = 32767;
	}
	for (int block = 0; block <= 8; ++block) {
		TInt64 mixed[480] = {};
		TInt64 reference[480] = {};
		for (int i = 0; i < 5; ++i) {
			if (block < begin[i] || block > end[i])
				continue;
			int first = (block - begin[i]) * 240;
			int offset = first * steps[i] / phases[i];
			int count = block == end[i] ? 0 : (first + 240) * steps[i] / phases[i] - offset;
			int left = 16384 - 137 * i;
			int right = 8192 + 251 * i;
			assert(sources[i].Mix(mixed, 240, data[i] + offset, count, 1, left, right) == count);
			for (int j = 0; j < 240; ++j) {
				int time = (first + j + 1) * steps[i];
				int phase = time % phases[i];
				const TInt16* taps = i ? Pcm::KPhases441[phase] : Pcm::KPhases147[phase];
				TInt64 sum = 0;
				for (int k = 0; k < Pcm::KTaps; ++k) {
					int index = time / phases[i] - 1 - k;
					if (index >= 0)
						sum += TInt64(data[i][index]) * taps[k];
				}
				reference[2 * j] += (sum * left) >> 14;
				reference[2 * j + 1] += (sum * right) >> 14;
			}
		}
		for (int j = 0; j < 480; ++j) {
			assert(mixed[j] == reference[j]);
			if (block == 8 && j >= 32)
				assert(mixed[j] == 0);
		}
	}
}

static void CheckToneReservations() {
	const TUint8 loop[] = { 0x11, 10, 5, 255, 0x6c, 25, 6, 0x0b };
	const TUint8 held[] = { 0x11, 10, 0x6c, 0, 0x0b };
	const TUint8 finite[] = { 0x11, 0, 5, 2, 0x6c, 255, 6, 0x40, 10, 0x0b };
	const TUint8 dtmf[] = { 0x11, 10, 0x0f, 4, '1', 20, 4, '2', 0, 0x10, 0x0b };
	assert(!IsFiniteToneSequence(loop, sizeof(loop)));
	assert(!IsFiniteToneSequence(held, sizeof(held)));
	assert(IsFiniteToneSequence(finite, sizeof(finite)));
	assert(!IsFiniteToneSequence(dtmf, sizeof(dtmf)));
}

int main() {
	CheckToneReservations();
	for (int mb = -10000; mb <= 2000; ++mb) {
		int expected = std::lround(4096 * std::pow(10.0, mb / 2000.0));
		assert(std::abs(Pcm::GainQ12(mb) - expected) <= 1);
	}
	CheckMembership();
	CheckRate(147, 160, Pcm::KPhases160);
	CheckRate(160, 147, Pcm::KPhases147);
	CheckRate(80, 441, Pcm::KPhases441);
	CheckRate(2, 3, Pcm::KPhases3);
	CheckRate(320, 441, Pcm::KPhases441);
	const TInt16 samples[][3] = {
		{ 32767, -32768, 32767 },
		{ 32767, -32768, 32767 },
		{ 32767, -32768, -32768 },
		{ 32767, -32768, -32768 },
		{ 32767, -32768, 7 }
	};
	TInt64 sum[3] = {};
	for (auto& source : samples)
		Pcm::Accumulate(sum, source, 3, 16384);
	assert(Pcm::Pack(sum[0]) == 32767 * 256);
	assert(Pcm::Pack(sum[1]) == -32768 * 256);
	assert(Pcm::Pack(sum[2]) == 5 * 256);

	TInt64 half[2] = {};
	const TInt16 pair[] = { -1, 1 };
	Pcm::Accumulate(half, pair, 2, 8192);
	assert(Pcm::Pack(half[0]) == -256 && Pcm::Pack(half[1]) == 256);
	Pcm::Accumulate(half, pair, 2, 8192);
	Pcm::Accumulate(half, samples[0], 2, 0);
	assert(Pcm::Pack(half[0]) == -256 && Pcm::Pack(half[1]) == 256);

	TInt64 input[80] = {};
	input[39] = 16384 * 16384;
	TInt history[Pcm::KTaps] = {};
	TInt64 output[960] = {};
	Pcm::Interpolate(input, 40, history, output);
	Pcm::Interpolate(input + 40, 40, history, output + 480);
	const double pi = std::acos(-1);
	for (int phase = 0; phase < 6; ++phase) {
		double impulse[16];
		double dc = 0;
		for (int j = 0; j < 16; ++j) {
			double x = pi * (j - 8 + phase / 6.0);
			impulse[j] = x == 0 ? 1 : std::sin(x) / x * (1 + std::cos(x / 8)) / 2;
			dc += impulse[j];
		}
		int total = 0;
		for (int frame = 0; frame < 80; ++frame) {
			int index = frame * 6 + phase;
			int left = index * 2;
			assert(output[left] == output[left + 1]);
			int tap = frame - 39;
			if (tap < 0 || tap >= 16) {
				assert(output[left] == 0);
				continue;
			}
			double ideal = impulse[tap] * 16384 / dc;
			assert(std::abs(Pcm::Pack(output[left]) / 256.0 - ideal) <= 2.5);
			total += Pcm::Pack(output[left]);
		}
		assert(total == 16384 * 256);
	}
	TInt64 loud[] = { 50000LL * 16384 };
	TInt64 stereo[12] = { -30000LL * 16384, -60000LL * 16384 };
	history[7] = 50000;
	Pcm::Interpolate(loud, 1, history, stereo);
	assert(Pcm::Pack(stereo[0]) == 20000 * 256);
	assert(Pcm::Pack(stereo[1]) == -10000 * 256);
	std::puts("DevSound PCM arithmetic, rational conversion and impulse checks passed");
}
