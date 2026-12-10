; PMB8876 physical memory map, register values for the EL71 and the linear addresses of the bootstrap I/O mappings

		INCLUDE	board.inc

KHwRomBaseAddr		EQU	0xA0000000		; NOR flash on EBU CS0, the ROM image starts at its first byte
KHwRomSize			EQU	0x04000000		; 64 MB on the EL71
KHwRamBaseAddr		EQU	0xB0000000		; SDRAM on EBU CS1; the board gives its size (board/*.inc)

KHwBaseEbu			EQU	0xF0000000
KHwBaseUsart0		EQU	0xF1000000
KHwBaseVic			EQU	0xF2800000
KHwBaseDmac			EQU	0xF3000000
KHwBaseGpio			EQU	0xF4300000
KHwBaseScu			EQU	0xF4400000
KHwBaseKeypad		EQU	0xF4D00000
KHwBaseTpu			EQU	0xF6400000
KHwBaseDif			EQU	0xF7100000

; GetHwBanks maps the modules in this order from KPrimaryIOBase, one 4 KB page each but DIF (inc/pmb8876.h has the same map)
KHwLinSeparation	EQU	0x1000
KHwLinBaseUsart0	EQU	KPrimaryIOBase + 0*KHwLinSeparation

; EBU: the SDRAM configuration the EL71 firmware writes
EBU_CON				EQU	0x10
EBU_SDRMREF0		EQU	0x40
EBU_SDRMCON0		EQU	0x50
EBU_SDRMOD0			EQU	0x60
EBU_ADDRSEL1		EQU	0x88
EBU_BUSCON1			EQU	0xC8
EBU_BUSAP1			EQU	0x108
KEbuCon				EQU	0x04000000		; SDCMSEL
KEbuBusCon1			EQU	0x30720200		; SDRAM, 16-bit port, DQM byte control, DLOAD, AALIGN
KEbuBusAp1			EQU	0x00000000
KEbuAddrSel1		EQU	KHwRamBaseAddr + KEbuAddrSel1Mask*16 + 1	; MASK, REGENAB
KEbuSdrMod0			EQU	0x00000033		; CAS latency 3, burst length 8
KEbuSdrmCon0		EQU	0x00D7A870
KEbuSdrmRef0		EQU	0x00000A19

; SCU watchdog: the boot ROM starts it
SCU_WDTCON0			EQU	0x24
SCU_WDTCON1			EQU	0x28
SCU_WDTCON0_ENDINIT	EQU	0x00000001
SCU_WDTCON0_WDTLCK	EQU	0x00000002
SCU_WDTCON0_WDTHPW1	EQU	0x000000F0
KScuWdtCon0Keep		EQU	0xFFFFFF01		; WDTREL, WDTPW and ENDINIT survive the password access
SCU_WDTCON1_WDTDR	EQU	0x00000008

; USART0, 115200 8N1 with the clocks the boot ROM leaves (dividers as the pmb887x-emu BSP usart_set_speed computes them)
USART_CLC			EQU	0x00
USART_CON			EQU	0x10
USART_BG			EQU	0x14
USART_FDV			EQU	0x18
USART_TXB			EQU	0x20
USART_RXFCON		EQU	0x40
USART_TXFCON		EQU	0x44
USART_FSTAT			EQU	0x48
USART_WHBCON		EQU	0x50
USART_FSTAT_TXFFL	EQU	0x00000F00
USART_FIFO_SIZE		EQU	8
KUsartClc			EQU	0x00000100		; RMC 1
KUsartBg			EQU	0x0000000D
KUsartFdv			EQU	0x000001FC
KUsartCon			EQU	0x00008811		; 8-bit asynchronous, one stop bit, receiver enabled, fractional divider
KUsartWhbCon		EQU	0x00000020		; SETREN
KUsartFifoCon		EQU	0x00000003		; FIFO enabled and flushed

GPIO_PIN11			EQU	0x4C			; USART0 RXD
GPIO_PIN12			EQU	0x50			; USART0 TXD
KGpioUsart0Rxd		EQU	0x00000001		; IS ALT0, PS ALT, input
KGpioUsart0Txd		EQU	0x00000010		; OS ALT0, PS ALT

	END
