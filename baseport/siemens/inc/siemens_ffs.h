#ifndef __SIEMENS_FFS_H__
#define __SIEMENS_FFS_H__

#include <e32def.h>

// The first run of blocks of the named Siemens FFS volume in a mapped piece of the flash: KErrNone and the offset
// and the number of blocks, or KErrNotFound
TInt SiemensFindFfsVolume(const TUint8* aFlash, TInt aSize, TInt aBlockSize, const TDesC8& aName, TInt& aStart,
	TInt& aBlocks);

#endif
