		GBLL	__VARIANT_S__
		GBLL	__PMB8876_S__

		INCLUDE	bootcpu.inc
		INCLUDE	pmb8876.inc

		AREA |Boot$$Code|, CODE, READONLY, ALIGN=6

;*******************************************************************************
; Set up the hardware (BoardInitialiseHardware in C, on a stack in the internal SRAM) and a temporary super page.
; Enter with r12 = ROM header, r14 = return address, no stack.
; Leave with r10 = super page (physical address).
;*******************************************************************************
	IMPORT	BoardInitialiseHardware
	IMPORT	Pmb8876WriteDebugChar

	EXPORT	InitialiseHardware
InitialiseHardware	ROUT
		mov		r11, lr
		adrl	r1, ParameterTable
		bl		InitCpu

		mov		r4, r12
		ldr		r13, =KHwSramBase + KHwSramSize
		ldr		r5, =KHwBaseEbu
		ldr		r5, [r5, #EBU_ADDRSEL0]
		bl		BoardInitialiseHardware
		ldr		r1, =KHwRestartPage
		str		r5, [r1]
		mov		r12, r4

		ldr		r10, =KHwRamBaseAddr + KHwRamSize - 0x2000	; the generic code moves the super page later
		add		r1, r10, #CpuPageOffset
		str		r0, [r1]
		str		r1, [r10, #SSuperPageBase_iMachineData]
		ldr		r0, =CFG_HWVD
		str		r0, [r10, #SSuperPageBase_iActiveVariant]
		mov		r0, #0
		str		r0, [r10, #SSuperPageBase_iHwStartupReason]
		adr		r0, BootTable
		str		r0, [r10, #SSuperPageBase_iBootTable]
		str		r12, [r10, #SSuperPageBase_iCodeBase]
		mrc		p15, 0, r0, c0, c0, 0
		str		r0, [r10, #SSuperPageBase_iCpuId]
		mov		pc, r11

; Report a fatal bootstrap error.
	EXPORT	Fault
Fault	ROUT
		b		BasicFaultHandler

; Restart the system under software control with the SoC reset (pmb887x-emu bsp/unit/scu/reset.c). The MMU stays on,
; so the modules are reached at their linear addresses. The clock generator keeps its settings over the reset and
; would start the boot ROM on the PLL, so they are cleared first, as the phone firmware does.
; Enter with the MMU on, r0 = restart mode (not kept over the reset).
	ALIGN	32, 0
	EXPORT	RestartEntry
RestartEntry	ROUT
		mrs		r1, cpsr
		orr		r1, r1, #0xC0
		msr		cpsr_c, r1
		ldr		r4, =KHwLinRestartPage
		ldr		r5, [r4], #4
		mov		r6, r4
		adr		r0, ResetFlash
		adr		r1, ResetFlashEnd
1
		ldr		r2, [r0], #4
		str		r2, [r6], #4
		cmp		r0, r1
		blo		%BT1
		mov		r0, #0
		mcr		p15, 0, r0, c7, c10, 4
		mcr		p15, 0, r0, c7, c5, 0
		ldr		r0, =KHwLinBaseGpio + GPIO_RF_CLK_PIN
		ldr		r1, =KHwLinBaseEbu
		ldr		r2, =KBootBusCon0
		blx		r4

		ldr		r1, =KHwLinBaseCgu
		mov		r0, #0
		str		r0, [r1, #CGU_CON1]
		str		r0, [r1, #CGU_CON2]
		str		r0, [r1, #CGU_CON3]
		ldr		r1, =KHwLinBaseScu
		mov		r3, #0
		bl		SetEndInit
		mov		r0, #0
		str		r0, [r1, #SCU_BOOT_FLAG]
		str		r0, [r1, #SCU_RST_CON]
		mov		r3, #SCU_WDTCON0_ENDINIT
		bl		SetEndInit
1
		b		%BT1

; EL71 v45 calls 0x0008AA88 in SRAM while NOR is unavailable. Keep all literal loads outside this block.
ResetFlash
		mov		r3, #GPIO_MANUAL
		str		r3, [r0]
		mov		r3, #GPIO_OUTPUT_LOW
		str		r3, [r0]
		str		r5, [r1, #EBU_ADDRSEL0]
		str		r2, [r1, #EBU_BUSCON0]
		mvn		r3, #0
		str		r3, [r1, #EBU_BUSAP0]
		mov		r3, #GPIO_INPUT_PULLUP
		str		r3, [r0]
		mov		r3, #GPIO_MANUAL
		str		r3, [r0]
		mov		r3, #KFlashResetDelay
1
		subs	r3, r3, #1
		bne		%BT1
		bx		lr
ResetFlashEnd

; ENDINIT protects the reset registers: a password access repeats WDTREL, WDTPW and ENDINIT and puts the WDTCON1
; IR/DR bits in WDTHPW0, then a modify access sets the new ENDINIT.
; Enter with r1 = SCU linear base, r3 = the new ENDINIT bit; r0 and r2 modified.
SetEndInit	ROUT
		ldr		r0, [r1, #SCU_WDTCON0]
		ldr		r2, =SCU_WDTCON0_WDTREL + SCU_WDTCON0_WDTPW + SCU_WDTCON0_ENDINIT
		and		r0, r0, r2
		ldr		r2, [r1, #SCU_WDTCON1]
		and		r2, r2, #SCU_WDTCON1_WDTIR + SCU_WDTCON1_WDTDR
		orr		r2, r2, r0
		orr		r2, r2, #SCU_WDTCON0_WDTHPW1
		str		r2, [r1, #SCU_WDTCON0]
		bic		r0, r0, #SCU_WDTCON0_ENDINIT
		orr		r0, r0, #SCU_WDTCON0_WDTHPW1 + SCU_WDTCON0_WDTLCK
		orr		r0, r0, r3
		str		r0, [r1, #SCU_WDTCON0]
		mov		pc, lr

;*******************************************************************************
; Get the list of RAM banks: the SDRAM, whose size is fixed by the board, so it is not probed.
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
		HW_MAPPING	KHwBaseI2c,		13,	HW_MULT_4K
		HW_MAPPING	KHwBaseUsart1,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseRtc,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseCgu,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseEbu,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseTpuRam,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseMmci,	2,	HW_MULT_4K
		HW_MAPPING	KHwBaseAdc,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseDsp,		3,	HW_MULT_4K
		HW_MAPPING	KHwBaseSim,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseStm,		1,	HW_MULT_4K
		HW_MAPPING	KHwBaseCapcom0,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseCapcom1,	1,	HW_MULT_4K
		HW_MAPPING	KHwSramBase,	2,	HW_MULT_4K
		HW_MAPPING	KHwRestartPage,	1,	HW_MULT_4K
		HW_MAPPING	KHwBaseSccu,	1,	HW_MULT_4K
		HW_MAPPING	KHwSleepPage,	1,	HW_MULT_4K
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
		stmfd	sp!, {r0-r3, r12, lr}
		mov		r1, r0
		GET_ADDRESS	r0, KHwBaseUsart0, KHwLinBaseUsart0
		bl		Pmb8876WriteDebugChar
		ldmfd	sp!, {r0-r3, r12, pc}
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
