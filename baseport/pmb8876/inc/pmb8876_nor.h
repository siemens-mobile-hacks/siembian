#ifndef __PMB8876_NOR_H__
#define __PMB8876_NOR_H__

#include <e32def.h>

// The part of the NOR flash on EBU CS0 that the board gives to the file system, and the start of the flash bank it
// begins in, where the chip answers its CFI query without disturbing the banks the ROM runs from
struct TNorArea {
	TUint32 iBankBase;
	TUint32 iBase;
	TInt iSize;
	TInt iBlockSize;
};

// Provided by the board
TInt NorBoardArea(TNorArea& aArea);

#endif
