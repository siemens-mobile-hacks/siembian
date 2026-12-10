#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876_nor.h>
#include <siemens_ffs.h>

// M58PR512J and M18: 64 MiB on CS0 in banks of 8 MiB with 256 KiB blocks; the bootcore starts the ROM at 0xA0080000
const TUint32 KFlashBase = 0xA0000000;
const TInt KFlashSize = 0x4000000;
const TInt KFlashBankSize = 0x800000;
const TInt KFlashBlockSize = 0x40000;
const TUint32 KRomBase = 0xA0080000;
_LIT8(KDriveVolume, "FFS_0");

// C: is the firmware's FFS_0 volume, searched for in the banks after the ROM, so the ROM keeps running while the
// flash programs
TInt NorBoardArea(TNorArea& aArea) {
	TUint32 romEnd = KRomBase + Epoc::RomHeader().iRomSize;
	TUint32 scanStart = (romEnd + KFlashBankSize - 1) & ~(KFlashBankSize - 1);
	TInt scanSize = KFlashBase + KFlashSize - scanStart;
	if (scanSize <= 0)
		return KErrNotSupported;

	DPlatChunkHw* chunk;
	TInt r = DPlatChunkHw::New(chunk, scanStart, scanSize, EMapAttrSupRo | EMapAttrFullyBlocking);
	if (r != KErrNone)
		return r;
	TInt start;
	TInt blocks;
	r = SiemensFindFfsVolume(reinterpret_cast<const TUint8*>(chunk->LinearAddress()), scanSize, KFlashBlockSize,
		KDriveVolume, start, blocks);
	chunk->Close(NULL);
	if (r != KErrNone)
		return r;

	aArea.iBase = scanStart + start;
	aArea.iBankBase = aArea.iBase & ~(KFlashBankSize - 1);
	aArea.iSize = blocks * KFlashBlockSize;
	aArea.iBlockSize = KFlashBlockSize;
	Kern::Printf("NOR: FFS_0 at %08X, %d blocks", aArea.iBase, blocks);
	return KErrNone;
}
