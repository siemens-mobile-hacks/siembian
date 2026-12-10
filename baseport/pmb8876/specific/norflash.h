#ifndef __NORFLASH_H__
#define __NORFLASH_H__

#include <e32def.h>

// One command to an Intel or ST NOR flash, run by NorFlashRun from RAM: iSetup at iAddress, then for a buffer
// program the word count and iWords words of iData from iAddress on, then iConfirm; for a CFI query (iConfirm 0)
// iWords words read from iAddress on into iData
struct TNorCommand {
	volatile TUint16* iAddress;
	TUint16* iData;
	TInt iWords;
	TUint16 iSetup;
	TUint16 iConfirm;
	volatile TUint32* iBusCon;
};

enum TNorFlashCommand {
	ENorProgramBuffer = 0xE9,
	ENorErase = 0x20,
	ENorUnlock = 0x60,
	ENorQueryCfi = 0x98,
	ENorConfirm = 0xD0,
	ENorUnlockConfirm = 0xD0
};

const TUint16 KNorStatusReady = 0x80;
const TUint16 KNorStatusErrors = 0x3A;

// Runs a command with the flash write-enabled in the EBU and interrupts masked, and waits in WFI while the flash is
// busy; before interrupts run, the program or erase is suspended, so any code may read the flash meanwhile, its own
// bank too. Copied to RAM and called there; returns the flash status.
extern "C" TUint16 NorFlashRun(TNorCommand* aCommand);
extern "C" const TUint8 NorFlashRunEnd[];

#endif
