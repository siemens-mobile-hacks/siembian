#ifndef __PMB8876_NOR_H__
#define __PMB8876_NOR_H__

#include <e32def.h>

// The part of the NOR flash that the board gives to the file system. It starts a flash bank, where the
// chip answers its CFI query without disturbing the banks the ROM runs from
struct TNorArea {
	TUint32 iBase;
	TInt iSize;
	TInt iBlockSize;
	TUint iChipSelect;
};

// Provided by the board
TInt NorBoardArea(TNorArea& aArea);

#endif
