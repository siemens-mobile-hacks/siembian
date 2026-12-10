#include <kernel/kernel.h>
#include <siemens_ffs.h>

// An ELKA FFS block ends with a 32-byte header: the volume name in 8 bytes, NUL padded, and at 12 the state word,
// whose top 26 bits read set while the block is formatted (third_party/sieffs/doc/stock-ffs.md F1)
const TInt KFfsHeaderSize = 32;
const TInt KFfsNameSize = 8;
const TInt KFfsStateOffset = 12;
const TUint32 KFfsStateFormattedMask = 0xFFFFFFC0;

_LIT8(KFfsNamePrefix, "FFS_");

static TBool IsFfsBlock(const TUint8* aHeader) {
	TPtrC8 name(aHeader, KFfsNameSize);
	if (name.Left(KFfsNamePrefix().Length()) != KFfsNamePrefix)
		return EFalse;
	TUint32 state = aHeader[KFfsStateOffset] | (aHeader[KFfsStateOffset + 1] << 8) |
		(aHeader[KFfsStateOffset + 2] << 16) | (aHeader[KFfsStateOffset + 3] << 24);
	return (state & KFfsStateFormattedMask) == KFfsStateFormattedMask;
}

// A block whose erase a cut of power left without its header stays in the area, so the volume keeps its blocks
static TBool IsErasedBlock(const TUint8* aHeader) {
	for (TInt i = 0; i < KFfsHeaderSize; ++i) {
		if (aHeader[i] != 0xFF)
			return EFalse;
	}
	return ETrue;
}

TInt SiemensFindFfsArea(const TUint8* aFlash, TInt aSize, TInt aBlockSize, TInt& aStart, TInt& aBlocks) {
	aBlocks = 0;
	for (TInt offset = 0; offset + aBlockSize <= aSize; offset += aBlockSize) {
		const TUint8* header = aFlash + offset + aBlockSize - KFfsHeaderSize;
		if (IsFfsBlock(header)) {
			if (aBlocks == 0)
				aStart = offset;
			aBlocks = (offset - aStart) / aBlockSize + 1;
		} else if (aBlocks > 0 && !IsErasedBlock(header)) {
			break;
		}
	}
	return aBlocks > 0 ? KErrNone : KErrNotFound;
}
