// PMB8876 (S-Gold2) ASSP: the clocks of the boot profile the bootstrap sets, as the EL71 firmware does at boot
// (cgu_initialize_early): the PLL at 104 MHz feeds the AHB, the CPU and the EBU; fSYS and FPI1 run at half of it.
// Shared by the C++ bootstrap and the kernel-side code.

#ifndef __PMB8876_CLOCK_H__
#define __PMB8876_CLOCK_H__

const TUint KHwCpuHz = 104000000;
const TUint KHwFsysHz = 52000000;
const TUint KHwFpi1Hz = 52000000;

#endif
