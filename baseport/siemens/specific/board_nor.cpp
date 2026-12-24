#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876.h>
#include <pmb8876_nor.h>
#include <kernel/kernboot.h>
#include <siemens_board.h>

// Phones share CS0 between XIP and C:. The 32 MiB emulator board puts C: on a second NOR on CS2.
const TInt KFlashBlockSize = 0x40000;
const TUint32 KFlashBase = 0xA0000000;
const TUint32 KPhoneFlashSize = 0x4000000;
const TUint32 KRomBase = 0xA0080000;
const TUint32 KDriveBase = 0xA3000000;
const TUint32 KLargeRomDriveBase = 0xA3700000;
const TUint32 KDriveEnd = 0xA3F40000;

TInt NorBoardArea(TNorArea& aArea) {
	TUint32 flashSize = reinterpret_cast<const TSiemensBootData*>(Kern::SuperPage().iMachineData)->iFlashSize;
	TUint32 romEnd = KRomBase + Epoc::RomHeader().iRomSize;
	TUint32 driveBase = romEnd > KDriveBase ? KLargeRomDriveBase : KDriveBase;
	if (flashSize > KPhoneFlashSize)
		driveBase = KFlashBase + KPhoneFlashSize;
	TUint32 driveEnd = flashSize > KPhoneFlashSize ? KFlashBase + flashSize : KDriveEnd;
	if (romEnd > driveBase) {
		Kern::Printf("NOR: the ROM ends at %08X, inside C: at %08X", romEnd, driveBase);
		return KErrCorrupt;
	}
	aArea.iChipSelect = flashSize > KPhoneFlashSize ? 2 : 0;
	aArea.iBase = driveBase;
	aArea.iSize = driveEnd - driveBase;
	aArea.iBlockSize = KFlashBlockSize;
	return KErrNone;
}
