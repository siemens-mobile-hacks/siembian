#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876.h>
#include <pmb8876_nor.h>
#include <siemens_board.h>

const TInt KFlashBlockSize = 0x40000;
const TUint32 KRomBase = 0xA0080000;
const TUint32 KDriveBase = 0xA3000000;
const TUint32 KLargeRomDriveBase = 0xA3700000;
const TUint32 KDriveEnd = 0xA3F40000;

TInt NorBoardArea(TNorArea& aArea) {
	TUint32 romEnd = KRomBase + Epoc::RomHeader().iRomSize;
	TUint32 driveBase = romEnd > KDriveBase ? KLargeRomDriveBase : KDriveBase;
	if (romEnd > driveBase) {
		Kern::Printf("NOR: the ROM ends at %08X, inside C: at %08X", romEnd, driveBase);
		return KErrCorrupt;
	}
	aArea.iChipSelect = KNorChipSelect;
	aArea.iBase = driveBase;
	aArea.iSize = KDriveEnd - driveBase;
	aArea.iBlockSize = KFlashBlockSize;
	return KErrNone;
}
