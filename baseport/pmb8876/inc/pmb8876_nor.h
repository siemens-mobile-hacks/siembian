#ifndef __PMB8876_NOR_H__
#define __PMB8876_NOR_H__

#include <e32def.h>

// The part of the NOR flash that the board gives to the file system. The driver uses its whole erase blocks
struct TNorArea {
	TUint32 iChipBase;
	TUint32 iBase;
	TInt iSize;
	TUint iChipSelect;
};

// Provided by the board
TInt NorBoardArea(TNorArea& aArea);

#endif
