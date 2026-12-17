#include <cassert>
#include <cstdint>

typedef uint32_t TUint32;
typedef int TInt;
#include "../baseport/pmb8876/specific/sim_atr.h"

int main() {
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
