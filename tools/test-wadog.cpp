#include <cassert>
#include <cstdint>
#include <cstdio>

typedef int TInt;
typedef bool TBool;
typedef uint32_t TUint32;
#include "../baseport/siemens/inc/siemens_wadog.h"
#include "../baseport/pmb8876/specific/sleep.h"

int main() {
	TPmWadog watchdog;
	const TUint32 edge = 0xfffc0000;
	watchdog.iLastEdge = edge;
	assert(!watchdog.CanToggle(edge + 449999));
	assert(watchdog.CanToggle(edge + 450000));
	assert(!watchdog.Due(edge + 550000));
	assert(!watchdog.Due(edge + 2199999));
	assert(watchdog.Due(edge + 2200000));
	assert(watchdog.Due(edge + 2500000));

	watchdog.iLastEdge = edge + 2500000;
	assert(!watchdog.Due(edge + 4400000));
	assert(watchdog.Due(edge + 4700000));

	TUint32 elapsed = 0;
	watchdog.iLastEdge = edge;
	assert(watchdog.SleepLimit(edge + 449999, elapsed) == 379);
	assert(elapsed == 449999);
	assert(SleepRequest(8, 476) == 0);
	assert(SleepRequest(9, 476) == 8);
	assert(SleepRequest(500, 7) == 0);
	assert(SleepRequest(500, 8) == 8);
	assert(SleepRequest(0x7fffffff, 600) == 541);

	watchdog.iLastEdge = edge + 450000;
	assert(watchdog.SleepLimit(watchdog.iLastEdge, elapsed) == 476);
	assert(SleepRequest(47, 476) == 46);
	watchdog.CorrectSleep(831, elapsed, 22);
	assert(watchdog.SleepLimit(831, elapsed) == 454);
	assert(elapsed == 101530);
	watchdog.CorrectSleep(901, elapsed, 46);
	assert(!watchdog.Due(901 + 2200000 - 313820 - 1));
	assert(watchdog.Due(901 + 2200000 - 313820));

	watchdog.iMode = TPmWadog::ERestart;
	assert(watchdog.SleepLimit(watchdog.iLastEdge, elapsed) == 0);
	assert(!watchdog.Due(watchdog.iLastEdge + 449999));
	assert(watchdog.Due(watchdog.iLastEdge + 450000));

	watchdog.iMode = TPmWadog::EPowerOffFailed;
	assert(!watchdog.Due(watchdog.iLastEdge + 112499));
	assert(watchdog.Due(watchdog.iLastEdge + 112500));
	puts("PASS PM_WADOG deadlines, delayed frame, STM wrap and shutdown");
}
