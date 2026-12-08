// PMB8876 (S-Gold2) variant: the linear addresses of the modules and the interrupt numbers.

#ifndef __PMB8876_H__
#define __PMB8876_H__

#include <e32const.h>
#include <mmboot.h>

// The bootstrap maps each module as one 4 KB page from KPrimaryIOBase, in the order of GetHwBanks in pmb8876.s
const TUint KHwLinSeparation = 0x1000;
const TLinAddr KHwBaseUsart0 = KPrimaryIOBase + 0 * KHwLinSeparation;
const TLinAddr KHwBaseVic = KPrimaryIOBase + 1 * KHwLinSeparation;
const TLinAddr KHwBaseTpu = KPrimaryIOBase + 2 * KHwLinSeparation;

const TInt KPmb8876InterruptCount = 170;

enum TPmb8876InterruptId
	{
	EIntTpuInt0 = 119
	};

#endif
