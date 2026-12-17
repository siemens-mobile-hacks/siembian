#include <cassert>
#include <cstdint>
#include <cstdio>

typedef int32_t TInt;
typedef int64_t TInt64;
typedef uint32_t TUint32;
#define NK_TICK_NUMERATOR_US 60000
#define NK_TICK_DENOMINATOR 13
#include "../symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka/nkern/tickperiod.h"

int main() {
	assert(tick_ratio::round_up(4615) == 1);
	assert(tick_ratio::round_up(4616) == 2);
	assert(tick_ratio::round_up(60000) == 13);
	assert(tick_ratio::round_up(60001) == 14);
	assert(tick_ratio::round_up(2147483647) == 465289);

	// A delay of 11010 us after one frame misses the 15625 us boundary by 5/13 us.
	assert(tick_ratio::delay_offset_us(1) + 11010 == 15626);
	assert(tick_ratio::delay_offset_us(13) == 60000);
	assert(tick_ratio::delay_offset_us(-1) == 0);

	// Synchronising after frame 10 moves the queue origin from frame 3 to 7.
	assert(1 + tick_ratio::system_ticks(7, -23125, 15625) == 3);
	assert(2 + tick_ratio::system_ticks(3, 13750, 15625) == 3);

	// 325 frames span exactly 96 system ticks. The remainder must survive timer rearming.
	TInt rounding = 0;
	TInt frames = 0;
	for (TInt tick = 1; tick <= 86400 * 64; ++tick) {
		TInt previous = rounding;
		TInt delta = tick_ratio::nearest(15625, previous, rounding);
		assert(tick_ratio::system_ticks(delta - 1, previous, 15625) == 0);
		assert(tick_ratio::system_ticks(delta, previous, 15625) == 1);
		frames += delta;
		assert(frames == (TInt64(tick) * 325 + 48) / 96);
		assert(TInt64(tick) * 15625 + tick_ratio::elapsed_us(0, rounding) == TInt64(frames) * 60000 / 13);
	}
	assert(frames == 18720000 && rounding == 0);

	// Largest interval accepted by TTickQ::StartTimer, followed by a partial synchronisation.
	assert(tick_ratio::nearest(1024000000, 0, rounding) == 221867);
	assert(tick_ratio::elapsed_us(13, rounding) == 61538);
	puts("PASS fractional frame deadlines, 24-hour clock and long timer rearming");
}
