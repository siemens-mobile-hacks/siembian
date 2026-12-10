// PMB8876 (S-Gold2) ASSP: what the generated register header of pmb887x-dev (pmb8876_regs.h, exported with
// this file) takes from its <pmb887x.h>: the register access and bit macros, for kernel-side Symbian code.

#ifndef __PMB887X_H__
#define __PMB887X_H__

#include <e32def.h>
#include "bitops.h"

#define MMIO8(addr)		(*(volatile TUint8*)(addr))
#define MMIO16(addr)	(*(volatile TUint16*)(addr))
#define MMIO32(addr)	(*(volatile TUint32*)(addr))

#endif
