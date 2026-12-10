/* ELF counterpart of kernel/eka/include/kernel/arm/bootstrap.lnk: the bootstrap is position independent, linked
   at 0, and runs from flash, so its C part has no writable data. */
ENTRY(ResetEntry)

SECTIONS {
	. = 0x00000000;
	.text ALIGN(0x40) : {
		*(.text) *(.text.*) *(.rdata) *(.rodata) *(.rodata.*)
	}
	.data : { *(.data) *(.data.*) *(.bss) *(.bss.*) *(COMMON) *(.got) *(.got.*) }
	/DISCARD/ : { *(.comment) *(.ARM.attributes) *(.ARM.exidx*) *(.note.*) }
}
ASSERT(SIZEOF(.data) == 0, "the bootstrap must not have writable data")
