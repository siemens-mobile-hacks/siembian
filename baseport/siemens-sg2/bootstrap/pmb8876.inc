		INCLUDE	board.ginc

KHwRomBaseAddr		EQU	0xA0080000		; the bootcore, BCORE and EELITE keep the first 512 KB of the NOR flash
KHwRomSize			EQU	0x01F80000		; up to the drive C: area at 0xA2000000
KHwSramBase			EQU	0x00080000
KHwSramSize			EQU	0x00018000

KHwBaseUsart0		EQU	0xF1000000
KHwBaseUsart1		EQU	0xF1800000
KHwBaseVic			EQU	0xF2800000
KHwBaseDmac			EQU	0xF3000000
KHwBaseGpio			EQU	0xF4300000
KHwBaseScu			EQU	0xF4400000
KHwBaseRtc			EQU	0xF4700000
KHwBaseKeypad		EQU	0xF4D00000
KHwBaseTpu			EQU	0xF6400000
KHwBaseDif			EQU	0xF7100000
KHwBaseI2c			EQU	0xF7600000

; GetHwBanks maps the modules in this order from KPrimaryIOBase, one 4 KB page each but DIF and I2C (inc/pmb8876.h has the same map)
KHwLinSeparation	EQU	0x1000
KHwLinBaseUsart0	EQU	KPrimaryIOBase + 0*KHwLinSeparation

	END
