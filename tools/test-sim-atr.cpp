#include <cassert>
#include <cstdint>

typedef uint32_t TUint32;
typedef uint8_t TUint8;
typedef unsigned int TUint;
typedef int TInt;
const TUint SIM_STAT_PARINT = 0x02;
const TUint SIM_STAT_OVRRUN = 0x04;
const TInt KErrNone = 0;
const TInt KErrNotFound = -1;
const TInt KErrTimedOut = -33;
const TInt KErrBadPower = -42;
const TInt KErrNotSupported = -5;
const TInt KErrCorrupt = -20;
#include "../baseport/pmb8876/specific/sim_atr.h"

int main() {
	const TUint8 inverse[] = { 0x3F };
	const TUint8 malformed[] = { 0x00 };
	const TUint8 direct[] = { 0x3B, 0x10, 0x95 };
	assert(SimAtrLength(inverse, 0) == 0);
	assert(SimAtrLength(inverse, 1) == KErrNotSupported);
	assert(SimAtrLength(malformed, 1) == KErrCorrupt);
	assert(SimAtrLength(direct, 1) == 0);
	assert(SimAtrLength(direct, 2) == 3);

	assert(SimAtrResult(KErrTimedOut, 0, direct, 0, sizeof(direct)) == KErrNotFound);
	assert(SimAtrResult(KErrTimedOut, 0, direct, 1, sizeof(direct)) == KErrTimedOut);
	assert(SimAtrResult(KErrTimedOut, SIM_STAT_PARINT, direct, 0, sizeof(direct)) == KErrCorrupt);
	assert(SimAtrResult(KErrTimedOut, SIM_STAT_OVRRUN, direct, 1, sizeof(direct)) == KErrCorrupt);
	assert(SimAtrResult(KErrBadPower, SIM_STAT_OVRRUN, direct, 0, sizeof(direct)) == KErrBadPower);
	assert(SimAtrResult(KErrNone, SIM_STAT_PARINT, direct, 3, sizeof(direct)) == KErrCorrupt);
	assert(SimAtrResult(KErrNone, 0, direct, 3, sizeof(direct)) == KErrNone);
	const TUint8 truncated[] = { 0x3B, 0x02, 0x01 };
	assert(SimAtrResult(KErrNone, 0, truncated, 4, sizeof(truncated)) == KErrCorrupt);

	TSimAtrTimer absent(0);
	assert(!absent.Expired(999999, 0));
	assert(absent.Expired(1000000, 0));

	const TUint32 ts = 6000;
	const TUint32 format = ts + 1098831;
	TSimAtrTimer delayed(0);
	assert(!delayed.Expired(ts, 1));
	assert(!delayed.Expired(ts + 200000, 1));
	assert(!delayed.Expired(format - 1, 1));
	assert(!delayed.Expired(format, 2));
	assert(!delayed.Expired(format + 99999, 2));
	assert(delayed.Expired(format + 100000, 2));

	const TUint32 nearWrap = 0xfff80000u;
	TSimAtrTimer partial(nearWrap);
	assert(!partial.Expired(nearWrap, 1));
	assert(!partial.Expired(nearWrap + 1098830u, 1));
	assert(partial.Expired(nearWrap + 1098831u, 1));
}
