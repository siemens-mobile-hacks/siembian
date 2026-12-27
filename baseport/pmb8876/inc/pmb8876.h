#ifndef __PMB8876_H__
#define __PMB8876_H__

#include <e32const.h>
#include <mmboot.h>
#include <pmb8876_map.h>
#include <pmb8876_regs.h>

const TPhysAddr KHwPhysDifTxd = (TPhysAddr)&DIF_TXD;
const TPhysAddr KHwPhysMciFifo = (TPhysAddr)&MCI_FIFO(0);
const TPhysAddr KHwPhysSimTx = (TPhysAddr)&SIM_TXB;
const TPhysAddr KHwPhysSimRx = (TPhysAddr)&SIM_RXB;

__ASSERT_COMPILE(KHwLinBase == KPrimaryIOBase);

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
