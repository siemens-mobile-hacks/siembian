; PMB8876 physical memory map and the linear addresses of the bootstrap I/O mappings; the board header gives the RAM

		INCLUDE	board.ginc

KHwRomBaseAddr		EQU	0xA0000000		; NOR flash on EBU CS0, the ROM image starts at its first byte
KHwRomSize			EQU	0x04000000		; 64 MB on the EL71
KHwSramBase			EQU	0x00080000		; internal SRAM, the stack of the C++ bootstrap
KHwSramSize			EQU	0x00018000

KHwBaseUsart0		EQU	0xF1000000
KHwBaseVic			EQU	0xF2800000
KHwBaseDmac			EQU	0xF3000000
KHwBaseGpio			EQU	0xF4300000
KHwBaseScu			EQU	0xF4400000
KHwBaseKeypad		EQU	0xF4D00000
KHwBaseTpu			EQU	0xF6400000
KHwBaseDif			EQU	0xF7100000
KHwBaseI2c			EQU	0xF7600000

; GetHwBanks maps the modules in this order from KPrimaryIOBase, one 4 KB page each but DIF and I2C (inc/pmb8876.h has the same map)
KHwLinSeparation	EQU	0x1000
KHwLinBaseUsart0	EQU	KPrimaryIOBase + 0*KHwLinSeparation

	END
