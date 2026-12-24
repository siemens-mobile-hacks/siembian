ENTRY(ResetEntry)

SECTIONS {
	. = 0x00000000;
	.text ALIGN(0x40) : {
		*(.text) *(.text.*) *(.rdata) *(.rodata) *(.rodata.*)
	}
	BootstrapSize = ALIGN(4);
	.data : { *(.data) *(.data.*) *(.bss) *(.bss.*) *(COMMON) *(.got) *(.got.*) }
	.firmware 0xFC00 (READONLY) : {
		. = 0x50;
		BYTE(0x00)
		. = 0x70;
		*(.firmware_identity)
		. = 0x100;
		FILL(0xFF)
		. = 0x200;
	}
	.bootcore 0xFE00 (READONLY) : {
		SHORT(0x0200)
		SHORT(0x534C)
		LONG(0xA0080000 + get_bkey)
		LONG(0xFFFFFFFF) /* Write service unavailable */
		FILL(0xFF)
		. = 0x200;
	}
	/DISCARD/ : { *(.comment) *(.ARM.attributes) *(.ARM.exidx*) *(.note.*) }
}
ASSERT(SIZEOF(.data) == 0, "the bootstrap must not have writable data")
ASSERT(get_bkey >= ResetEntry && get_bkey < ADDR(.firmware) && (get_bkey & 3) == 0, "invalid bootcore read service")

ASSERT(BootstrapSize <= 0x4000, "bootstrap exceeds SRAM copy area")
