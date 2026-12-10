		INCLUDE	pmb8876.inc

		B	ResetEntry

	IF	CFG_DebugBootRom
	IMPORT	HandleUndef
	IMPORT	HandleSwi
	IMPORT	HandleAbtPrefetch
	IMPORT	HandleAbtData
	IMPORT	HandleRsvdVector
	IMPORT	HandleIrq
	IMPORT	HandleFiq

		B	HandleUndef
		B	HandleSwi
		B	HandleAbtPrefetch
		B	HandleAbtData
		B	HandleRsvdVector
		B	HandleIrq
		B	HandleFiq
	ELSE
		FAULT
		FAULT
		FAULT
		FAULT
		FAULT
		FAULT
		FAULT
	ENDIF

BootRomHeaderPad
		%	0x30 - (BootRomHeaderPad - TheRomHeader)

		DCD	KHwRomBaseAddr
		DCD	0xFFFFFFFF - KHwRomBaseAddr
		DCD	KHwRomBaseAddr + ResetEntry - TheRomHeader
		DCB	"CJKT"

		END
