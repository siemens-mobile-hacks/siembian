#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876.h>
#include <pmb8876_map.h>
#include <pmb8876_nor.h>
#include <siemens_board.h>
#include <siemens_eeprom.h>

const TUint32 KRomOffset = 0x80000;

// C: takes the first chip from the end of the ROM to the EEPROM. When the ROM runs from RAM, the flash still belongs to
// the phone's firmware
TInt NorBoardArea(TNorArea& aArea) {
	const TPmb8876FlashChip& chip = Pmb8876Assp::BootData().iFlash[0];
	const TRomHeader& rom = Epoc::RomHeader();
	if (Epoc::LinearToPhysical(rom.iRomBase) >= KHwRamBase)
		return KErrAccessDenied;
	TUint32 start = chip.iBase + KRomOffset + rom.iRomSize;
	TUint32 end;
	TInt r = SiemensEeprom::FindFreeFlash(chip, start, end);
	if (r != KErrNone)
		return r;
	aArea.iChipSelect = chip.iChipSelect;
	aArea.iChipBase = chip.iBase;
	aArea.iBase = start;
	aArea.iSize = end - start;
	return KErrNone;
}
