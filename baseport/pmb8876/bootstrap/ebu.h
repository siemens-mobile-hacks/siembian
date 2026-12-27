#ifndef __EBU_H__
#define __EBU_H__

#include "pmb8876_init.h"

const TUint32 KNsPerSecond = 1000000000;

static inline TUint32 NsToClocks(TUint32 aNs, TUint32 aHz) {
	return static_cast<TUint32>((static_cast<TUint64>(aNs) * aHz + KNsPerSecond - 1) / KNsPerSecond);
}

// The window of an EBU chip select is 2^(27 - MASK) bytes
static inline TUint32 EbuAddrSel(TUint32 aBase, TUint32 aSizeLog2) {
	return aBase | ((27 - aSizeLog2) << EBU_ADDRSEL_MASK_SHIFT) | EBU_ADDRSEL_REGENAB;
}

#endif
