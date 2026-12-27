#ifndef __PMB8876_MAP_H__
#define __PMB8876_MAP_H__

// tools/build-bootstrap.sh converts this file for the assembler, so it holds plain constants only

const TUint KHwFlashBase = 0xA0000000;
const TUint KHwRamBase = 0xB0000000;

const TUint KHwPhysItcm = 0x00010000;
const TUint KHwPhysDtcm = 0x00012000;
const TUint KHwPhysSram = 0x00080000;
const TUint KHwSramSize = 0x00018000;
const TUint KHwPhysSleepPage = 0x00082000;
const TUint KHwPhysNorPage = 0x00083000;
const TUint KHwPhysBootCopy = 0x00084000;
const TUint KHwPhysPageDirectory = 0x00088000;
const TUint KHwPhysPageTables = 0x0008C000;
const TUint KHwPhysRestartPage = 0x00096000;

const TUint KHwPhysEbu = 0xF0000000;
const TUint KHwPhysUsart0 = 0xF1000000;
const TUint KHwPhysSim = 0xF1300000;
const TUint KHwPhysUsart1 = 0xF1800000;
const TUint KHwPhysUsb = 0xF2200000;
const TUint KHwPhysVic = 0xF2800000;
const TUint KHwPhysDmac = 0xF3000000;
const TUint KHwPhysCapcom0 = 0xF4000000;
const TUint KHwPhysCapcom1 = 0xF4100000;
const TUint KHwPhysGpio = 0xF4300000;
const TUint KHwPhysScu = 0xF4400000;
const TUint KHwPhysCgu = 0xF4500000;
const TUint KHwPhysSccu = 0xF4600000;
const TUint KHwPhysRtc = 0xF4700000;
const TUint KHwPhysStm = 0xF4B00000;
const TUint KHwPhysAdc = 0xF4C00000;
const TUint KHwPhysKeypad = 0xF4D00000;
const TUint KHwPhysDsp = 0xF6000000;
const TUint KHwPhysTpu = 0xF6400000;
const TUint KHwPhysTpuRam = 0xF6401000;
const TUint KHwPhysDif = 0xF7100000;
const TUint KHwPhysMmci = 0xF7300000;
const TUint KHwPhysI2c = 0xF7600000;

// Linear addresses, one 4 KB page each unless noted. KHwLinBase is KPrimaryIOBase of the memory model
const TUint KHwLinBase = 0x63000000;
const TUint KHwLinSeparation = 0x1000;
const TUint KHwBaseUsart0 = KHwLinBase + 0 * KHwLinSeparation;
const TUint KHwBaseVic = KHwLinBase + 1 * KHwLinSeparation;
const TUint KHwBaseTpu = KHwLinBase + 2 * KHwLinSeparation;
const TUint KHwBaseGpio = KHwLinBase + 3 * KHwLinSeparation;
const TUint KHwBaseScu = KHwLinBase + 4 * KHwLinSeparation;
const TUint KHwBaseDmac = KHwLinBase + 5 * KHwLinSeparation;
const TUint KHwBaseDif = KHwLinBase + 6 * KHwLinSeparation;		// 9 pages: the registers and DIF_TXD at 0x8000
const TUint KHwBaseKeypad = KHwLinBase + 15 * KHwLinSeparation;
const TUint KHwBaseI2c = KHwLinBase + 16 * KHwLinSeparation;	// 13 pages: the registers, I2C_TXD at 0x8000 and I2C_RXD at 0xC000
const TUint KHwBaseUsart1 = KHwLinBase + 29 * KHwLinSeparation;
const TUint KHwBaseRtc = KHwLinBase + 30 * KHwLinSeparation;
const TUint KHwBaseCgu = KHwLinBase + 31 * KHwLinSeparation;
const TUint KHwBaseEbu = KHwLinBase + 32 * KHwLinSeparation;
const TUint KHwBaseTpuRam = KHwLinBase + 33 * KHwLinSeparation;
const TUint KHwBaseMmci = KHwLinBase + 34 * KHwLinSeparation;	// 2 pages: the wrapper and the PL180 at 0x1000
const TUint KHwBaseAdc = KHwLinBase + 36 * KHwLinSeparation;
const TUint KHwBaseDsp = KHwLinBase + 37 * KHwLinSeparation;	// 3 pages
const TUint KHwBaseSim = KHwLinBase + 40 * KHwLinSeparation;
const TUint KHwBaseStm = KHwLinBase + 41 * KHwLinSeparation;
const TUint KHwBaseCapcom0 = KHwLinBase + 42 * KHwLinSeparation;
const TUint KHwBaseCapcom1 = KHwLinBase + 43 * KHwLinSeparation;
const TUint KHwBaseSram = KHwLinBase + 44 * KHwLinSeparation;	// 2 pages
const TUint KHwRestartPage = KHwLinBase + 46 * KHwLinSeparation;
const TUint KHwBaseSccu = KHwLinBase + 47 * KHwLinSeparation;
const TUint KHwSleepPage = KHwLinBase + 48 * KHwLinSeparation;
const TUint KHwNorPage = KHwLinBase + 49 * KHwLinSeparation;
const TUint KHwItcm = KHwLinBase + 50 * KHwLinSeparation;		// 2 pages: the vectors and the interrupt code
const TUint KHwIrqPage = KHwLinBase + 51 * KHwLinSeparation;
const TUint KHwClockPage = KHwLinBase + 52 * KHwLinSeparation;
const TUint KHwBaseUsb = KHwLinBase + 53 * KHwLinSeparation;

#endif
