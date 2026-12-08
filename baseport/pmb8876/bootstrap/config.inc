; PMB8876 (S-Gold2) bootstrap configuration

	GBLL	CFG_DebugBootRom
	GBLL	CFG_CPU_ARM926J

; The boot ROM header must be at offset 0x30 of the flash, inside the ROM header jump area
	GBLL	CFG_CustomVectors

	INIT_NUMERIC_CONSTANT	CFG_HWVD, 0x09880001

	END
