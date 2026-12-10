#include <kernel/kernel.h>
#include <siemens_ffs.h>

// An ELKA FFS block ends with a 32-byte header: the volume name in 8 bytes, NUL padded, and at 12 the state word,
// whose top 26 bits read set while the block is formatted (third_party/sieffs/doc/stock-ffs.md F1)
const TInt KFfsHeaderSize = 32;
const TInt KFfsNameSize = 8;
const TInt KFfsStateOffset = 12;
const TUint32 KFfsStateFormattedMask = 0xFFFFFFC0;

static TBool IsVolumeBlock(const TUint8* aHeader, const TDesC8& aName) {
	TPtrC8 name(aHeader, KFfsNameSize);
	TInt length = name.Locate('\0');
	if (length == KErrNotFound || name.Left(length) != aName)
		return EFalse;
	TUint32 state = aHeader[KFfsStateOffset] | (aHeader[KFfsStateOffset + 1] << 8) |
		(aHeader[KFfsStateOffset + 2] << 16) | (aHeader[KFfsStateOffset + 3] << 24);
	return (state & KFfsStateFormattedMask) == KFfsStateFormattedMask;
}

TInt SiemensFindFfsVolume(const TUint8* aFlash, TInt aSize, TInt aBlockSize, const TDesC8& aName, TInt& aStart,
		TInt& aBlocks) {
	aBlocks = 0;
	for (TInt offset = 0; offset + aBlockSize <= aSize; offset += aBlockSize) {
		if (IsVolumeBlock(aFlash + offset + aBlockSize - KFfsHeaderSize, aName)) {
			if (aBlocks == 0)
				aStart = offset;
			++aBlocks;
		} else if (aBlocks > 0) {
			break;
		}
	}
	return aBlocks > 0 ? KErrNone : KErrNotFound;
}
