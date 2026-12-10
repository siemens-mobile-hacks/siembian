#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876.h>
#include <pmb8876_nor.h>

// M58PR512J and M18: 64 MiB on CS0 with 256 KiB blocks; the bootcore starts the ROM at 0xA0080000 and EEFULL and
// EXIT end the 64 MiB. C: takes the banks after the ROM up to EEFULL, or, on a larger flash (the bootstrap widens the
// chip select to it), all of the flash above the first 64 MiB. The ROM build keeps to it (ROM_SIZE in
// tools/board.sh).
const TInt KFlashBlockSize = 0x40000;
const TUint32 KFlashBase = 0xA0000000;
const TUint32 KPhoneFlashSize = 0x4000000;
const TUint32 KRomBase = 0xA0080000;
const TUint32 KDriveBase = 0xA3000000;
const TUint32 KDriveEnd = 0xA3F40000;

static TUint32 FlashWindowSize() {
	TUint32 mask = (EBU_ADDRSEL(0) & EBU_ADDRSEL_MASK) >> EBU_ADDRSEL_MASK_SHIFT;
	return 1u << (27 - mask);
}

TInt NorBoardArea(TNorArea& aArea) {
	TUint32 flashSize = FlashWindowSize();
	TUint32 driveBase = flashSize > KPhoneFlashSize ? KFlashBase + KPhoneFlashSize : KDriveBase;
	TUint32 driveEnd = flashSize > KPhoneFlashSize ? KFlashBase + flashSize : KDriveEnd;
	TUint32 romEnd = KRomBase + Epoc::RomHeader().iRomSize;
	if (romEnd > driveBase) {
		Kern::Printf("NOR: the ROM ends at %08X, inside C: at %08X", romEnd, driveBase);
		return KErrCorrupt;
	}
	aArea.iBase = driveBase;
	aArea.iSize = driveEnd - driveBase;
	aArea.iBlockSize = KFlashBlockSize;
	return KErrNone;
}
