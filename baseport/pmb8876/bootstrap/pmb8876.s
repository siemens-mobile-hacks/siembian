; PMB8876 (S-Gold2) variant bootstrap: hardware initialisation and the BootTable functions of the generic EKA2
; bootstrap for the EL71.

		GBLL	__VARIANT_S__
		GBLL	__PMB8876_S__

		INCLUDE	bootcpu.inc
		INCLUDE	pmb8876.inc

		AREA |Boot$$Code|, CODE, READONLY, ALIGN=6

;*******************************************************************************
; Stop the watchdog, bring up the SDRAM and the debug port, set up a temporary super page.
; Enter with r12 = ROM header, r14 = return address, no stack.
; Leave with r10 = super page (physical address).
;*******************************************************************************
	EXPORT	InitialiseHardware
InitialiseHardware	ROUT
		mov		r13, lr
		adrl	r1, ParameterTable
		bl		InitCpu

; Watchdog: each change needs a password access, which repeats the WDTCON1 IR/DR bits in WDTHPW0, then a modify
; access; the new WDTCON1 takes effect when ENDINIT is set again.
		ldr		r1, =KHwBaseScu
		ldr		r0, [r1, #SCU_WDTCON0]
		ldr		r2, =KScuWdtCon0Keep
		and		r0, r0, r2
		orr		r2, r0, #SCU_WDTCON0_WDTHPW1
		str		r2, [r1, #SCU_WDTCON0]
		bic		r0, r0, #SCU_WDTCON0_ENDINIT
		orr		r2, r0, #SCU_WDTCON0_WDTHPW1 :OR: SCU_WDTCON0_WDTLCK
		str		r2, [r1, #SCU_WDTCON0]
		mov		r2, #SCU_WDTCON1_WDTDR
		str		r2, [r1, #SCU_WDTCON1]
		orr		r2, r0, #SCU_WDTCON0_WDTHPW1 :OR: SCU_WDTCON1_WDTDR
		str		r2, [r1, #SCU_WDTCON0]
		orr		r2, r0, #SCU_WDTCON0_WDTHPW1 :OR: SCU_WDTCON0_WDTLCK :OR: SCU_WDTCON0_ENDINIT
		str		r2, [r1, #SCU_WDTCON0]

		ldr		r1, =KHwBaseEbu
		ldr		r0, =KEbuCon
		str		r0, [r1, #EBU_CON]
		ldr		r0, =KEbuBusCon1
		str		r0, [r1, #EBU_BUSCON1]
		ldr		r0, =KEbuBusAp1
		str		r0, [r1, #EBU_BUSAP1]
		ldr		r0, =KEbuAddrSel1
		str		r0, [r1, #EBU_ADDRSEL1]
		ldr		r0, =KEbuSdrMod0
		str		r0, [r1, #EBU_SDRMOD0]
		ldr		r0, =KEbuSdrmCon0
		str		r0, [r1, #EBU_SDRMCON0]
		ldr		r0, =KEbuSdrmRef0
		str		r0, [r1, #EBU_SDRMREF0]

	IF	CFG_DebugBootRom
		ldr		r1, =KHwBaseUsart0
		ldr		r0, =KUsartClc
		str		r0, [r1, #USART_CLC]
		ldr		r0, =KUsartBg
		str		r0, [r1, #USART_BG]
		ldr		r0, =KUsartFdv
		str		r0, [r1, #USART_FDV]
		ldr		r0, =KUsartCon
		str		r0, [r1, #USART_CON]
		ldr		r0, =KUsartWhbCon
		str		r0, [r1, #USART_WHBCON]
		ldr		r0, =KUsartFifoCon
		str		r0, [r1, #USART_RXFCON]
		str		r0, [r1, #USART_TXFCON]
		ldr		r1, =KHwBaseGpio
		ldr		r0, =KGpioUsart0Rxd
		str		r0, [r1, #GPIO_PIN11]
		ldr		r0, =KGpioUsart0Txd
		str		r0, [r1, #GPIO_PIN12]
	ENDIF

		ldr		r10, =KHwRamBaseAddr + KHwRamSize - 0x2000	; the generic code moves the super page later
		ldr		r0, =CFG_HWVD
		str		r0, [r10, #SSuperPageBase_iActiveVariant]
		mov		r0, #0
		str		r0, [r10, #SSuperPageBase_iHwStartupReason]
		add		r0, r10, #CpuPageOffset
		str		r0, [r10, #SSuperPageBase_iMachineData]
		adr		r0, BootTable
		str		r0, [r10, #SSuperPageBase_iBootTable]
		str		r12, [r10, #SSuperPageBase_iCodeBase]
		mrc		p15, 0, r0, c0, c0, 0
		str		r0, [r10, #SSuperPageBase_iCpuId]
		mov		pc, r13

; Report a fatal bootstrap error.
	EXPORT	Fault
Fault	ROUT
		b		BasicFaultHandler

; Restart the system under software control.
; A software restart needs the SoC reset, which is not modelled yet: stop here, as the template bootstrap does.
	ALIGN	32, 0
	EXPORT	RestartEntry
RestartEntry	ROUT
		sub		pc, pc, #8

;*******************************************************************************
; Get the list of RAM banks: the EL71 SDRAM, whose size is fixed by the board, so it is not probed.
; Enter with r10 = super page, r12 = ROM header, r13 = stack.
; Leave with r0 = list of (base, size) pairs ending with a zero size; nothing else modified.
;*******************************************************************************
GetRamBanks	ROUT
		adr		r0, %FT1
		mov		pc, lr
1
		DCD		KHwRamBaseAddr + RAM_VERBATIM, KHwRamSize
		DCD		0, 0

;*******************************************************************************
; Get the list of ROM banks: the whole NOR flash, which SetupRomBank trims to the ROM image (a bank of zero size
; ends the list).
; Enter with r10 = super page, r12 = ROM header, r13 = stack.
; Leave with r0 = list of SRomBank entries ending with four zero words; nothing else modified.
;*******************************************************************************
GetRomBanks	ROUT
		adr		r0, %FT1
		mov		pc, lr
1
		ROM_BANK	KHwRomBaseAddr, KHwRomSize, 0, ROM_WIDTH_16, ERomTypeXIPFlash, 0, 0
		DCD		0, 0, 0, 0

;*******************************************************************************
; Get the list of I/O mappings, made from KPrimaryIOBase in this order (see pmb8876.inc).
; Enter with r10 = super page, r12 = ROM header, r13 = stack.
; Leave with r0 = list of HW_MAPPING entries ending with a zero word; nothing else modified.
;*******************************************************************************
GetHwBanks	ROUT
		adr		r0, %FT1
		mov		pc, lr
1
		HW_MAPPING	KHwBaseUsart0,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseVic,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseTpu,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseGpio,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseScu,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseDmac,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseDif,		9,	HW_MULT_4K
		HW_MAPPING	KHwBaseKeypad,	1,	HW_MULT_4K
		DCD		0

;*******************************************************************************
; RAM bank initialisation after InitialiseHardware: nothing more is needed.
; Enter with r1 = bank physical base, r3 = byte lane validity or 0xFFFFFFFF, r10, r12, r13 as usual.
; Leave with no registers modified.
;*******************************************************************************
SetupRamBank	ROUT
		mov		pc, lr

;*******************************************************************************
; ROM bank sizing: the bank holds exactly the ROM image, so its size comes from the ROM header.
; Enter with r11 = SRomBank of the bank, or 0 for the preliminary call; r10, r12, r13 as usual.
; Leave with the SRomBank size updated; r1 modified.
;*******************************************************************************
SetupRomBank	ROUT
		cmp		r11, #0
		moveq	pc, lr
		ldr		r1, [r12, #TRomHeader_iRomSize]
		str		r1, [r11, #SRomBank_iSize]
		mov		pc, lr

;*******************************************************************************
; Reserve physical RAM for platform-specific purposes: none.
; Enter with r10 = super page, r11 = preallocated RAM list, r12 = ROM header, r13 = stack.
; Leave with no registers modified.
;*******************************************************************************
ReservePhysicalMemory	ROUT
		mov		pc, lr

;*******************************************************************************
; Return the platform parameter given by r0 (TBootParam): no parameters are overridden.
; Enter with r0 = parameter number.
; Leave with r0 = value and N clear if supplied, N set otherwise; r0-r2 modified.
;*******************************************************************************
GetParameters	ROUT
		adr		r1, ParameterTable
		b		FindParameter
ParameterTable
		DCD		-1

;*******************************************************************************
; Final platform-specific initialisation before the kernel boots: none.
; Enter with r10 = super page, r11 = kernel TRomImageHeader, r12 = ROM header, r13 = stack.
; Leave with no registers modified.
;*******************************************************************************
FinalInitialise	ROUT
		mov		pc, lr

;*******************************************************************************
; Output a character to the debug port: USART0, the only one on the EL71, so TRomHeader::iDebugPort is not used.
; Enter with r0 = character, r13 = stack.
; Leave with nothing modified.
;*******************************************************************************
DoWriteC	ROUT
	IF	CFG_DebugBootRom
		stmfd	sp!, {r1, r2, lr}
		GET_ADDRESS	r1, KHwBaseUsart0, KHwLinBaseUsart0
1
		ldr		r2, [r1, #USART_FSTAT]
		and		r2, r2, #USART_FSTAT_TXFFL
		cmp		r2, #USART_FIFO_SIZE :SHL: 8
		bhs		%BT1
		str		r0, [r1, #USART_TXB]
		ldmfd	sp!, {r1, r2, pc}
	ELSE
		mov		pc, lr
	ENDIF

BootTable
		DCD		DoWriteC
		DCD		GetRamBanks
		DCD		SetupRamBank
		DCD		GetRomBanks
		DCD		SetupRomBank
		DCD		GetHwBanks
		DCD		ReservePhysicalMemory
		DCD		GetParameters
		DCD		FinalInitialise
		DCD		HandleAllocRequest
		DCD		GetPdeValue
		DCD		GetPteValue
		DCD		PageTableUpdate
		DCD		EnableMmu

		BTP_ENTRY	CLIENT_DOMAIN, PERM_RORO, CACHE_WT		; ROM
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RWNO, CACHE_WB		; kernel data/stack/heap
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RWNO, CACHE_WB		; super page/CPU page
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RWNO, CACHE_WT		; page directory/tables
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RORO, CACHE_WT		; exception vectors
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RWNO, CACHE_NCNB	; hardware registers
		DCD			0										; unused (minicache flush)
		DCD			0										; unused (maincache flush)
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RWNO, CACHE_WB		; page table info
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RWRW, CACHE_WB		; user RAM
		BTP_ENTRY	CLIENT_DOMAIN, PERM_RORO, CACHE_NCNB	; temporary identity mapping
		BTP_ENTRY	CLIENT_DOMAIN, UNC_PERM,  CACHE_NCNB	; uncached

		END
