#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876_nor.h>

// M58PR512J and M18: 64 MiB on CS0 in banks of 8 MiB with 256 KiB blocks. The bootcore starts the ROM at
// 0xA0080000; C: takes the banks after it up to EEFULL, so the ROM keeps running while the flash programs, and the
// ROM build keeps to it (romsize in textshell.oby, tools/mkflash.py)
const TInt KFlashBlockSize = 0x40000;
const TUint32 KRomBase = 0xA0080000;
const TUint32 KDriveBase = 0xA3000000;
const TUint32 KDriveEnd = 0xA3F40000;

TInt NorBoardArea(TNorArea& aArea) {
	TUint32 romEnd = KRomBase + Epoc::RomHeader().iRomSize;
	if (romEnd > KDriveBase) {
		Kern::Printf("NOR: the ROM ends at %08X, inside C: at %08X", romEnd, KDriveBase);
		return KErrCorrupt;
	}
	aArea.iBase = KDriveBase;
	aArea.iSize = KDriveEnd - KDriveBase;
	aArea.iBlockSize = KFlashBlockSize;
	return KErrNone;
}
