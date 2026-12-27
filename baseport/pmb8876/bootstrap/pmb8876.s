		GBLL	__VARIANT_S__
		GBLL	__PMB8876_S__

		INCLUDE	bootcpu.inc
		INCLUDE	pmb8876.inc

		AREA |Boot$$Code|, CODE, READONLY, ALIGN=6

;*******************************************************************************
; Set up the hardware (BoardInitialiseHardware in C, on a stack in the internal SRAM) and a temporary super page.
; BoardInitialiseHardware returns its boot data, which starts the CPU page of the super page.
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
		ldr		r13, =KHwPhysSram + KHwSramSize
		ldr		r5, =KHwPhysEbu
		ldr		r5, [r5, #EBU_ADDRSEL0]
		ldr		r0, =KHwPhysBootCopy
		ldr		r1, =BootstrapSize
		mov		r2, #0
CopyBootstrap
		ldr		r3, [r4, r2]
		str		r3, [r0, r2]
		add		r2, r2, #4
		cmp		r2, r1
		blo		CopyBootstrap
		mcr		p15, 0, r2, c7, c10, 4
		mcr		p15, 0, r2, c7, c5, 0
		ldr		r1, =BoardInitialiseHardware
		add		r3, r0, r1
		mov		r0, r4
		blx		r3
		ldr		r1, =KHwPhysItcm + 0x11
		mcr		p15, 0, r1, c9, c1, 1
		ldr		r1, =KHwPhysDtcm + 0x11
		mcr		p15, 0, r1, c9, c1, 0
		ldr		r1, =KHwPhysRestartPage
		str		r5, [r1]
		mov		r12, r4

		sub		r10, r0, #CpuPageOffset		; the generic code moves the super page later
		str		r0, [r10, #SSuperPageBase_iMachineData]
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
		ldr		r4, =KHwRestartPage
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
		ldr		r0, =KHwBaseGpio + GPIO_PIN0 + 4*CFG_FlashResetGpio
		ldr		r1, =KHwBaseEbu
		ldr		r2, =KBootBusCon0
		bx		r4

; EL71 v45 calls 0x0008AA88 in SRAM while NOR is unavailable. Copy the reset sequence and its literal pool together.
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

		ldr		r1, =KHwBaseCgu
		mov		r0, #0
		str		r0, [r1, #CGU_CON1]
		str		r0, [r1, #CGU_CON2]
		str		r0, [r1, #CGU_CON3]
		ldr		r1, =KHwBaseScu
		mov		r3, #0
		bl		SetEndInit
		mov		r0, #0
		str		r0, [r1, #SCU_BOOT_FLAG]
		str		r0, [r1, #SCU_RST_CON]
		mov		r3, #SCU_WDTCON0_ENDINIT
		bl		SetEndInit
1
		b		%BT1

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

		LTORG
ResetFlashEnd

;*******************************************************************************
; Get the list of RAM banks from the boot data: the SRAM page tables and the SDRAM.
; Enter with r10 = super page, r12 = ROM header, r13 = stack.
; Leave with r0 = list of (base, size) pairs ending with a zero size; nothing else modified.
;*******************************************************************************
GetRamBanks	ROUT
		ldr		r0, [r10, #SSuperPageBase_iMachineData]
		add		r0, r0, #TPmb8876BootData_iRamBanks
		mov		pc, lr

;*******************************************************************************
; Get the list of ROM banks: one, which SetupRomBank sets to the ROM image (a bank of zero size ends the list).
; Enter with r10 = super page, r12 = ROM header, r13 = stack.
; Leave with r0 = list of SRomBank entries ending with four zero words; nothing else modified.
;*******************************************************************************
GetRomBanks	ROUT
		adr		r0, %FT1
		mov		pc, lr
1
		ROM_BANK	KHwFlashBase, 0x100000, 0, ROM_WIDTH_16, ERomTypeXIPFlash, 0, 0
		DCD		0, 0, 0, 0

;*******************************************************************************
; Get the list of I/O mappings, see pmb8876_map.h.
; Enter with r10 = super page, r12 = ROM header, r13 = stack.
; Leave with r0 = list of HW_MAPPING entries ending with a zero word; nothing else modified.
;*******************************************************************************
GetHwBanks	ROUT
		adr		r0, %FT1
		mov		pc, lr
1
		HW_MAPPING_EXT2	KHwPhysUsart0,	1,	HW_MULT_4K, KHwBaseUsart0
		HW_MAPPING_EXT2	KHwPhysVic,		1,	HW_MULT_4K, KHwBaseVic
		HW_MAPPING_EXT2	KHwPhysTpu,		1,	HW_MULT_4K, KHwBaseTpu
		HW_MAPPING_EXT2	KHwPhysGpio,	1,	HW_MULT_4K, KHwBaseGpio
		HW_MAPPING_EXT2	KHwPhysScu,		1,	HW_MULT_4K, KHwBaseScu
		HW_MAPPING_EXT2	KHwPhysDmac,	1,	HW_MULT_4K, KHwBaseDmac
		HW_MAPPING_EXT2	KHwPhysDif,		9,	HW_MULT_4K, KHwBaseDif
		HW_MAPPING_EXT2	KHwPhysKeypad,	1,	HW_MULT_4K, KHwBaseKeypad
		HW_MAPPING_EXT2	KHwPhysI2c,		13,	HW_MULT_4K, KHwBaseI2c
		HW_MAPPING_EXT2	KHwPhysUsart1,	1,	HW_MULT_4K, KHwBaseUsart1
		HW_MAPPING_EXT2	KHwPhysRtc,		1,	HW_MULT_4K, KHwBaseRtc
		HW_MAPPING_EXT2	KHwPhysCgu,		1,	HW_MULT_4K, KHwBaseCgu
		HW_MAPPING_EXT2	KHwPhysEbu,		1,	HW_MULT_4K, KHwBaseEbu
		HW_MAPPING_EXT2	KHwPhysTpuRam,	1,	HW_MULT_4K, KHwBaseTpuRam
		HW_MAPPING_EXT2	KHwPhysMmci,	2,	HW_MULT_4K, KHwBaseMmci
		HW_MAPPING_EXT2	KHwPhysAdc,		1,	HW_MULT_4K, KHwBaseAdc
		HW_MAPPING_EXT2	KHwPhysDsp,		3,	HW_MULT_4K, KHwBaseDsp
		HW_MAPPING_EXT2	KHwPhysSim,		1,	HW_MULT_4K, KHwBaseSim
		HW_MAPPING_EXT2	KHwPhysStm,		1,	HW_MULT_4K, KHwBaseStm
		HW_MAPPING_EXT2	KHwPhysCapcom0,	1,	HW_MULT_4K, KHwBaseCapcom0
		HW_MAPPING_EXT2	KHwPhysCapcom1,	1,	HW_MULT_4K, KHwBaseCapcom1
		HW_MAPPING_EXT2	KHwPhysSram,	2,	HW_MULT_4K, KHwBaseSram
		HW_MAPPING_EXT2	KHwPhysRestartPage,	1,	HW_MULT_4K, KHwRestartPage
		HW_MAPPING_EXT2	KHwPhysSccu,	1,	HW_MULT_4K, KHwBaseSccu
		HW_MAPPING_EXT2	KHwPhysSleepPage,	1,	HW_MULT_4K, KHwSleepPage
		HW_MAPPING_EXT2	KHwPhysNorPage,		1,	HW_MULT_4K, KHwNorPage
		HW_MAPPING_EXT2	KHwPhysItcm,		2,	HW_MULT_4K, KHwItcm
		HW_MAPPING_EXT2	KHwPhysBootCopy,	1,	HW_MULT_4K, KHwClockPage
		HW_MAPPING_EXT2	KHwPhysUsb,		1,	HW_MULT_4K, KHwBaseUsb
		DCD		0

;*******************************************************************************
; RAM bank initialisation after InitialiseHardware: nothing more is needed.
; Enter with r1 = bank physical base, r3 = byte lane validity or 0xFFFFFFFF, r10, r12, r13 as usual.
; Leave with no registers modified.
;*******************************************************************************
SetupRamBank	ROUT
		mov		pc, lr

;*******************************************************************************
; ROM bank sizing: the bank holds exactly the ROM image.
; Enter with r11 = SRomBank of the bank, or 0 for the preliminary call; r10, r12, r13 as usual.
; Leave with the SRomBank base and size updated; r1 modified.
;*******************************************************************************
SetupRomBank	ROUT
		cmp		r11, #0
		moveq	pc, lr
		str		r12, [r11, #SRomBank_iBase]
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
; Keep the SRAM bank visible to the moving memory model for SPageInfo, but start
; the generic allocator at SDRAM. Boot L2 tables are packed four to a page.
BoardAlloc	ROUT
		cmp		r2, #BMA_Init
		beq		InitSramTables
		cmp		r2, #BMA_PageDirectory
		ldreq	r0, =KHwPhysPageDirectory
		moveq	pc, lr
		cmp		r2, #BMA_PageTable
		beq		AllocSramTable
		cmp		r2, #BMA_Kernel
		bne		HandleAllocRequest
; AllocAndMap keeps the next linear address in r5. Preserve EKA's stack guards.
		ldr		r0, =KExcptStacksLinearBase + KPageSize
		cmp		r5, r0
		ldreq	r0, =KHwPhysDtcm
		moveq	pc, lr
		add		r0, r0, #2*KPageSize
		cmp		r5, r0
		ldreq	r0, =KHwPhysDtcm + KPageSize
		moveq	pc, lr
		b		HandleAllocRequest

InitSramTables
		stmfd	sp!, {r1, r3, lr}
		ldr		r3, [r10, #SSuperPageBase_iRamBootData]
		add		r1, r3, #SRamBank_sz
		str		r1, [r10, #SSuperPageBase_iRamBootData]
		bl		HandleAllocRequest
		str		r3, [r10, #SSuperPageBase_iRamBootData]
		ldr		r1, [r10, #SSuperPageBase_iMachineData]
		ldr		r0, =KHwPhysPageTables
		str		r0, [r1, #TPmb8876BootData_iNextPageTable]
		ldmfd	sp!, {r1, r3, pc}

; MapSingleEntry passes the remaining mapping size in r3. Only spill full
; groups of four ROM tables so a partial SDRAM page cannot supply the I/O L2.
AllocSramTable
		stmfd	sp!, {r1, r3, r4}
		mov		r0, r3
		ldr		r1, [r10, #SSuperPageBase_iBootAlloc]
		ldr		r3, [r1, #SAllocData_iNextPageTable]
		tst		r3, #0xC00
		bne		DefaultTable
		ldr		r4, [r10, #SSuperPageBase_iMachineData]
		ldr		r3, [r4, #TPmb8876BootData_iNextPageTable]
		cmp		r0, #0x400000
		ldrlo	r0, =KHwPhysRestartPage
		ldrhs	r0, =KHwPhysRestartPage - 3*KPageSize
		cmp		r3, r0
		bhs		DefaultTable
		add		r0, r3, #KPageSize
		str		r0, [r4, #TPmb8876BootData_iNextPageTable]
		add		r0, r3, #0x400
		str		r0, [r1, #SAllocData_iNextPageTable]
		mov		r0, r3
		ldmfd	sp!, {r1, r3, r4}
		mov		pc, lr
DefaultTable
		ldmfd	sp!, {r1, r3, r4}
		b		HandleAllocRequest

; MapSingleSmallPage combines r1 with the returned permissions.
BoardPte	ROUT
		cmp		r2, #BTP_Vector
		ldreq	r1, =KHwPhysItcm
		b		GetPteValue

; Copy the kernel vector page through the writable ITCM alias.
; Enter with r10 = super page, r11 = kernel TRomImageHeader, r12 = ROM header, r13 = stack.
; Leave with no registers modified.
;*******************************************************************************
FinalInitialise	ROUT
		stmfd	sp!, {r0-r4, lr}
		ldr		r0, [r11, #TRomImageHeader_iCodeAddress]
		ldr		r1, =KHwItcm
		add		r2, r1, #KPageSize
1
		ldr		r3, [r0], #4
		str		r3, [r1], #4
		cmp		r1, r2
		blo		%BT1
		mov		r0, #0
		mcr		p15, 0, r0, c7, c10, 4
		mcr		p15, 0, r0, c7, c5, 0

; Extend PT0 with the remaining SRAM pages for the kernel L2 allocator.
		ldr		r0, [r10, #SSuperPageBase_iMachineData]
		ldr		r1, [r0, #TPmb8876BootData_iNextPageTable]
		ldr		r3, =KHwPhysRestartPage
		subs	r3, r3, r1
		beq		TablesReady
		mov		r0, #KPageTableBase
		mov		r4, #0
2
		ldr		r2, [r0, r4]
		cmp		r2, #0
		addne	r4, r4, #4
		bne		%BT2
		add		r0, r0, r4, lsl #10
		mov		r2, #BTP_PageTable
		mov		r4, #KPageShift
		bl		MapContiguous
TablesReady
		ldmfd	sp!, {r0-r4, pc}

;*******************************************************************************
; Output a character to the debug port: USART0, the only one on the EL71, so TRomHeader::iDebugPort is not used.
; Enter with r0 = character, r13 = stack.
; Leave with nothing modified.
;*******************************************************************************
DoWriteC	ROUT
	IF	CFG_DebugBootRom
		stmfd	sp!, {r0-r3, r12, lr}
		mov		r1, r0
		GET_ADDRESS	r0, KHwPhysUsart0, KHwBaseUsart0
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
		DCD		BoardAlloc
		DCD		GetPdeValue
		DCD		BoardPte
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
