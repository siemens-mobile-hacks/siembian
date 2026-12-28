#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876.h>
#include <pmb8876_map.h>
#include <pmb8876_nor.h>
#include <siemens_board.h>
#include <siemens_eeprom.h>

const TUint32 KRomOffset = 0x80000;

// C: takes every chip from its start, or from the end of the ROM, to the EEPROM. When the ROM runs from RAM, the flash
// still belongs to the phone's firmware
TInt NorBoardAreas(TNorArea (&aAreas)[KMaxFlashChips], TInt& aCount) {
	const TPmb8876BootData& boot = Pmb8876Assp::BootData();
	const TRomHeader& rom = Epoc::RomHeader();
	if (Epoc::LinearToPhysical(rom.iRomBase) >= KHwRamBase)
		return KErrAccessDenied;
	TUint32 romEnd = boot.iFlash[0].iBase + KRomOffset + rom.iRomSize;
	aCount = 0;
	for (TUint i = 0; i < boot.iFlashCount; ++i) {
		const TPmb8876FlashChip& chip = boot.iFlash[i];
		TUint32 start = Max(chip.iBase, romEnd);
		if (start >= chip.iBase + chip.iSize)
			continue;
		TUint32 end;
		TInt r = SiemensEeprom::FindFreeFlash(chip, start, end);
		if (r != KErrNone)
			return r;
		aAreas[aCount].iBase = start;
		aAreas[aCount].iSize = end - start;
		++aCount;
	}
	return KErrNone;
}
