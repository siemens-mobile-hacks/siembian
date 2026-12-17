#include <cassert>
#include <cstdint>
#include <cstdio>

typedef int TInt;
typedef bool TBool;
typedef uint32_t TUint32;
#include "../baseport/siemens/inc/siemens_wadog.h"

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

	assert(watchdog.IdleLimit(edge + 2170000, 3000) == 9);
	assert(watchdog.IdleLimit(edge + 2199999, 3000) == 0);
	assert(watchdog.IdleLimit(edge + 2200001, 3000) == 0);

	watchdog.iLastEdge = edge + 2500000;
	assert(!watchdog.Due(edge + 4400000));
	assert(watchdog.Due(edge + 4700000));

	watchdog.iMode = TPmWadog::ERestart;
	assert(watchdog.IdleLimit(watchdog.iLastEdge, 3000) == 0);
	assert(!watchdog.Due(watchdog.iLastEdge + 449999));
	assert(watchdog.Due(watchdog.iLastEdge + 450000));

	watchdog.iMode = TPmWadog::EPowerOffFailed;
	assert(!watchdog.Due(watchdog.iLastEdge + 112499));
	assert(watchdog.Due(watchdog.iLastEdge + 112500));
	puts("PASS PM_WADOG deadlines, delayed frame, STM wrap, idle and shutdown");
}
