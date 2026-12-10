#ifndef __SIEMENS_FFS_H__
#define __SIEMENS_FFS_H__

#include <e32def.h>

// The first run of blocks of the firmware's FFS volumes (FFS_0, FFS_1, ...) in a mapped piece of the flash:
// KErrNone and the offset and the number of blocks, or KErrNotFound
TInt SiemensFindFfsArea(const TUint8* aFlash, TInt aSize, TInt aBlockSize, TInt& aStart, TInt& aBlocks);

#endif
