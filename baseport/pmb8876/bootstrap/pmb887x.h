// PMB8876 (S-Gold2) ASSP bootstrap: what the generated register header of pmb887x-dev (pmb8876_regs.h) takes from
// its <pmb887x.h>, for the C++ part of the bootstrap, which runs before the kernel and has no Symbian headers: the
// Symbian integer types it uses and the register access and bit macros.

#ifndef __PMB887X_H__
#define __PMB887X_H__

typedef unsigned char TUint8;
typedef unsigned short TUint16;
typedef unsigned int TUint32;
typedef unsigned int TUint;
typedef unsigned long long TUint64;

#include "bitops.h"

#define MMIO8(addr)		(*(volatile TUint8*)(addr))
#define MMIO16(addr)	(*(volatile TUint16*)(addr))
#define MMIO32(addr)	(*(volatile TUint32*)(addr))

#endif
