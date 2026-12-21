#include <cassert>
#include <cstdint>
#include <cstdio>

typedef uint32_t TUint32;
#include "../baseport/pmb8876/specific/governor.h"

int main() {
	cpu_load load = { 0xfffff000, 0 };
	load.record_idle(1000, 0);
	load.record_idle(5600, 22 * 4615);
	TUint32 elapsed = 0x1000u - load.last_tick_us;
	assert(elapsed == 104122);
	assert(elapsed - load.idle_us == 1592);

	TCpuGovernor frames = {};
	for (int i = 0; i < 5; ++i) {
		TUint32 us = i % 2 ? 4616 : 4615;
		assert(frames.Sample(ECpu104MHz, us, us, ECpu104MHz) == ECpu104MHz);
	}
	assert(frames.Sample(ECpu104MHz, 4615, 4615, ECpu104MHz) == ECpu208MHz);

	TCpuGovernor governor = {};
	TPmb8876CpuLevel level = ECpu104MHz;
	level = governor.Sample(level, 3000000, 100, level);
	assert(level == ECpu52MHz);

	// Frequent short interrupt handlers must not keep the CPU boosted.
	for (int i = 0; i < 128; ++i)
		assert(governor.Sample(level, 3000, 150, level) == ECpu52MHz);

	level = governor.Sample(level, 3000, 2900, level);
	assert(level == ECpu208MHz);
	for (int i = 0; i < 64; ++i)
		assert(governor.Sample(level, 3000, 3000, level) == ECpu208MHz);

	// The same 35 million cycles/s in bursts at 208 and 104 MHz.
	for (int i = 0; i < 32; ++i)
		level = governor.Sample(level, 3000, i % 16 < 3 ? 2700 : 0, level);
	assert(level == ECpu104MHz);
	for (int i = 0; i < 320; ++i)
		assert(governor.Sample(level, 3000, i % 16 < 6 ? 2700 : 0, level) == ECpu104MHz);

	// A 21 ms decoder burst must not boost. An idle tick breaks the streak.
	for (int i = 0; i < 7; ++i)
		assert(governor.Sample(level, 3000, 3000, level) == ECpu104MHz);
	assert(governor.Sample(level, 3000, 0, level) == ECpu104MHz);
	for (int i = 0; i < 7; ++i)
		assert(governor.Sample(level, 3000, 3000, level) == ECpu104MHz);

	// A continuous 24 ms burst must boost even across a window boundary.
	for (int i = 0; i < 13; ++i)
		assert(governor.Sample(level, 3000, 900, level) == ECpu104MHz);
	for (int i = 0; i < 7; ++i)
		assert(governor.Sample(level, 3000, 3000, level) == ECpu104MHz);
	level = governor.Sample(level, 3000, 3000, level);
	assert(level == ECpu208MHz);
	level = governor.Sample(level, 150000, 20, level);
	assert(level == ECpu52MHz);

	for (int i = 0; i < 32; ++i)
		level = governor.Sample(level, 3000, 1900, level);
	assert(level == ECpu104MHz);
	for (int i = 0; i < 32; ++i)
		assert(governor.Sample(level, 3000, 900, level) == ECpu104MHz);
	for (int i = 0; i < 32; ++i)
		level = governor.Sample(level, 3000, 500, level);
	assert(level == ECpu52MHz);
	puts("PASS: idle, short IRQs, sustained load, periodic decoder bursts and hysteresis");
}
