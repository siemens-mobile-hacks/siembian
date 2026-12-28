#ifndef __PMB8876_NOR_H__
#define __PMB8876_NOR_H__

#include <e32def.h>
#include <pmb8876_boot.h>

// Every NOR flash the bootstrap found, by physical address. While a flash bank is busy, reads of it return the flash
// status, so all direct reads go between ReadStart and ReadStop of the same range, and nothing is written or erased
// there. The thread is in a critical section meanwhile. A range must lie in one chip. Threads only
class Pmb8876Nor {
public:
	static void Init();
	IMPORT_C static TInt ReadStart(TPhysAddr aAddress, TInt aSize, const TUint8*& aData);
	IMPORT_C static void ReadStop(TPhysAddr aAddress, TInt aSize);
	IMPORT_C static TInt Program(TPhysAddr aAddress, const TUint8* aData, TInt aSize);
	// Both ends of the range must be block boundaries
	IMPORT_C static TInt Erase(TPhysAddr aAddress, TInt aSize);
	// Blocks of one chip may differ in size, the largest one is a multiple of the others
	IMPORT_C static TInt LargestBlock(TPhysAddr aAddress, TInt& aSize);
	IMPORT_C static TInt ReadOtp(TPhysAddr aChip, TInt aOffset, TUint8* aData, TInt aSize);
};

// A part of the NOR flash, in one chip, that the board gives to the file system
struct TNorArea {
	TPhysAddr iBase;
	TInt iSize;
};

// Provided by the board: up to one area in every chip, in the order of the addresses. The areas make one drive
TInt NorBoardAreas(TNorArea (&aAreas)[KMaxFlashChips], TInt& aCount);

#endif
