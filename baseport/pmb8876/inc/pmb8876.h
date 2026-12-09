// PMB8876 (S-Gold2) variant: the linear addresses of the modules and the interrupt numbers.

#ifndef __PMB8876_H__
#define __PMB8876_H__

#include <e32const.h>
#include <mmboot.h>

// The bootstrap maps the modules from KPrimaryIOBase in the order of GetHwBanks in pmb8876.s, one 4 KB page each but DIF
const TUint KHwLinSeparation = 0x1000;
const TLinAddr KHwBaseUsart0 = KPrimaryIOBase + 0 * KHwLinSeparation;
const TLinAddr KHwBaseVic = KPrimaryIOBase + 1 * KHwLinSeparation;
const TLinAddr KHwBaseTpu = KPrimaryIOBase + 2 * KHwLinSeparation;
const TLinAddr KHwBaseGpio = KPrimaryIOBase + 3 * KHwLinSeparation;
const TLinAddr KHwBaseScu = KPrimaryIOBase + 4 * KHwLinSeparation;
const TLinAddr KHwBaseDmac = KPrimaryIOBase + 5 * KHwLinSeparation;
const TLinAddr KHwBaseDif = KPrimaryIOBase + 6 * KHwLinSeparation;		// 9 pages: the registers and DIF_TXD at 0x8000
const TLinAddr KHwBaseKeypad = KPrimaryIOBase + 15 * KHwLinSeparation;

// Physical addresses of the registers a DMA channel addresses
const TPhysAddr KHwPhysDif = 0xF7100000;

const TInt KPmb8876InterruptCount = 170;

enum TPmb8876InterruptId
	{
	EIntDmacErr = 35,
	EIntDmacCh0 = 36,			// one line per channel up to EIntDmacCh0 + 7
	EIntKeypadInt0 = 108,		// a key is pressed
	EIntKeypadInt3 = 111,		// the keys are released
	EIntTpuInt0 = 119
	};

#endif
