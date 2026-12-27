#ifndef __PMB8876_H__
#define __PMB8876_H__

#include <e32const.h>
#include <mmboot.h>
#include <pmb8876_regs.h>

const TPhysAddr KHwPhysDifTxd = (TPhysAddr)&DIF_TXD;
const TPhysAddr KHwPhysMciFifo = (TPhysAddr)&MCI_FIFO(0);
const TPhysAddr KHwPhysSimTx = (TPhysAddr)&SIM_TXB;
const TPhysAddr KHwPhysSimRx = (TPhysAddr)&SIM_RXB;

// The bootstrap maps the modules from KPrimaryIOBase in the order of GetHwBanks in pmb8876.s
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
const TLinAddr KHwBaseUsart1 = KPrimaryIOBase + 29 * KHwLinSeparation;
const TLinAddr KHwBaseRtc = KPrimaryIOBase + 30 * KHwLinSeparation;
const TLinAddr KHwBaseCgu = KPrimaryIOBase + 31 * KHwLinSeparation;
const TLinAddr KHwBaseEbu = KPrimaryIOBase + 32 * KHwLinSeparation;
const TLinAddr KHwBaseTpuRam = KPrimaryIOBase + 33 * KHwLinSeparation;
const TLinAddr KHwBaseMmci = KPrimaryIOBase + 34 * KHwLinSeparation;		// 2 pages: the wrapper and the PL180 at 0x1000
const TLinAddr KHwBaseAdc = KPrimaryIOBase + 36 * KHwLinSeparation;
const TLinAddr KHwBaseDsp = KPrimaryIOBase + 37 * KHwLinSeparation;
const TLinAddr KHwBaseSim = KPrimaryIOBase + 40 * KHwLinSeparation;
const TLinAddr KHwBaseStm = KPrimaryIOBase + 41 * KHwLinSeparation;
const TLinAddr KHwBaseCapcom0 = KPrimaryIOBase + 42 * KHwLinSeparation;
const TLinAddr KHwBaseCapcom1 = KPrimaryIOBase + 43 * KHwLinSeparation;
const TLinAddr KHwBaseSram = KPrimaryIOBase + 44 * KHwLinSeparation;		// First two pages

const TLinAddr KHwBaseSccu = KPrimaryIOBase + 47 * KHwLinSeparation;
const TLinAddr KHwSleepPage = KPrimaryIOBase + 48 * KHwLinSeparation;
const TLinAddr KHwNorPage = KPrimaryIOBase + 49 * KHwLinSeparation;
const TLinAddr KHwIrqPage = KPrimaryIOBase + 51 * KHwLinSeparation;
const TLinAddr KHwClockPage = KPrimaryIOBase + 52 * KHwLinSeparation;
const TLinAddr KHwBaseUsb = KPrimaryIOBase + 53 * KHwLinSeparation;

#undef SCCU_BASE
#define SCCU_BASE	KHwBaseSccu
#undef STM_BASE
#define STM_BASE	KHwBaseStm
#undef SIM_BASE
#define SIM_BASE	KHwBaseSim
#undef DSP_BASE
#define DSP_BASE	KHwBaseDsp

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
#undef RTC_BASE
#define RTC_BASE	KHwBaseRtc
#undef CGU_BASE
#define CGU_BASE	KHwBaseCgu
#undef EBU_BASE
#define EBU_BASE	KHwBaseEbu
#undef TPU_RAM_BASE
#define TPU_RAM_BASE	KHwBaseTpuRam
#undef MMCI_BASE
#define MMCI_BASE	KHwBaseMmci
#undef ADC_BASE
#define ADC_BASE	KHwBaseAdc
#undef MCI_BASE
#define MCI_BASE	(KHwBaseMmci + 0x1000)
#undef USB_BASE
#define USB_BASE	KHwBaseUsb

#endif
