#ifndef __PMB8876_NORFLASH_H__
#define __PMB8876_NORFLASH_H__

#include <e32def.h>

// One command to an Intel or ST NOR flash, run by NorFlashRun from SRAM: iSetup at iAddress, then for a buffer
// program the word count and iWords words of iData from iAddress on, then iConfirm; for a CFI query or an
// identifier read (iConfirm 0) iWords words read from iAddress on into iData
struct TNorCommand {
	volatile TUint16* iAddress;
	TUint16* iData;
	TInt iWords;
	TUint16 iSetup;
	TUint16 iConfirm;
	volatile TUint32* iBusCon;	// set by RunNorCommand
};

enum TNorFlashCommand {
	ENorProgramBuffer = 0xE9,
	ENorErase = 0x20,
	ENorUnlock = 0x60,
	ENorReadIdentifier = 0x90,
	ENorQueryCfi = 0x98,
	ENorConfirm = 0xD0,
	ENorUnlockConfirm = 0xD0
};

const TUint16 KNorStatusReady = 0x80;
const TUint16 KNorStatusErrors = 0x3A;

// Pmb8876Assp::RunNorCommand runs a command from SRAM through the write region of the flash (pmb8876_boot.h) with
// interrupts masked, and waits in WFI while the flash is busy; before interrupts run, the program or erase is suspended,
// so any code may read the flash meanwhile, its own bank too. It returns the flash status.

#endif
