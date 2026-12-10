// PMB8876 (S-Gold2) ASSP: the module registers, their linear addresses and the interrupt numbers.
//
// The register, field and interrupt names (VIC_*_IRQ, VIC_IRQ_COUNT) come from the generated header of
// pmb887x-dev. Its single-instance modules address their registers from a physical XXX_BASE; this header
// rebinds each base the bootstrap maps to its linear address, so the generated register macros work in
// kernel-side code.

#ifndef __PMB8876_H__
#define __PMB8876_H__

#include <e32const.h>
#include <mmboot.h>
#include <pmb8876_regs.h>

// Physical addresses of the registers a DMA channel addresses
const TPhysAddr KHwPhysDif = DIF_BASE;

// The bootstrap maps the modules from KPrimaryIOBase in the order of GetHwBanks in pmb8876.s, one 4 KB page
// each but DIF and I2C
const TUint KHwLinSeparation = 0x1000;
const TLinAddr KHwBaseUsart0 = KPrimaryIOBase + 0 * KHwLinSeparation;
const TLinAddr KHwBaseVic = KPrimaryIOBase + 1 * KHwLinSeparation;
const TLinAddr KHwBaseTpu = KPrimaryIOBase + 2 * KHwLinSeparation;
const TLinAddr KHwBaseGpio = KPrimaryIOBase + 3 * KHwLinSeparation;
const TLinAddr KHwBaseScu = KPrimaryIOBase + 4 * KHwLinSeparation;
const TLinAddr KHwBaseDmac = KPrimaryIOBase + 5 * KHwLinSeparation;
const TLinAddr KHwBaseDif = KPrimaryIOBase + 6 * KHwLinSeparation;		// 9 pages: the registers and DIF_TXD at 0x8000
const TLinAddr KHwBaseKeypad = KPrimaryIOBase + 15 * KHwLinSeparation;
const TLinAddr KHwBaseI2c = KPrimaryIOBase + 16 * KHwLinSeparation;		// 13 pages: the registers, I2C_TXD at 0x8000 and I2C_RXD at 0xC000

#undef USART0
#define USART0		KHwBaseUsart0
#undef VIC_BASE
#define VIC_BASE	KHwBaseVic
#undef TPU_BASE
#define TPU_BASE	KHwBaseTpu
#undef GPIO_BASE
#define GPIO_BASE	KHwBaseGpio
#undef SCU_BASE
#define SCU_BASE	KHwBaseScu
#undef DMAC_BASE
#define DMAC_BASE	KHwBaseDmac
#undef DIF_BASE
#define DIF_BASE	KHwBaseDif
#undef KEYPAD_BASE
#define KEYPAD_BASE	KHwBaseKeypad
#undef I2C_BASE
#define I2C_BASE	KHwBaseI2c

#endif
