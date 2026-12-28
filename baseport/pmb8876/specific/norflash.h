#ifndef __NORFLASH_H__
#define __NORFLASH_H__

#include <arm.h>
#include <pmb8876.h>

// The code of nor_ram.mmp runs from RAM, farther from the ROM than a direct call reaches
#pragma long_calls
#include <nor-sync.h>

extern "C" {

// The only ROM code that nor_ram.mmp calls, tools/link-nor-ram.sh checks it. The flash is readable when it does
void NorRomLock(DMutex* aLock);
void NorRomUnlock(DMutex* aLock);
void NorRomSleep(TUint32 aUs);

extern TUint8 NorRamStart[];
extern TUint8 NorRamEnd[];

}
#pragma long_calls_off

struct TNorChip {
	nor_die_t iDie;
	TPhysAddr iBase;
	TPhysAddr iRomStart;
	TPhysAddr iRomEnd;
	DMutex* iLock;
	DMutex* iCommandLock;
	NThreadBase* iCommandThread;
	volatile TUint32* iBusCon;
	TUint32 iInterrupts;
};

#endif
