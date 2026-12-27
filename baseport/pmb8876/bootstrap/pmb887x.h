#ifndef __PMB887X_H__
#define __PMB887X_H__

typedef unsigned char TUint8;
typedef unsigned short TUint16;
typedef unsigned int TUint32;
typedef int TInt;
typedef unsigned int TUint;
typedef bool TBool;
typedef unsigned long long TUint64;

#include "bitops.h"

#define MMIO8(addr)		(*(volatile TUint8*)(addr))
#define MMIO16(addr)	(*(volatile TUint16*)(addr))
#define MMIO32(addr)	(*(volatile TUint32*)(addr))

#endif
