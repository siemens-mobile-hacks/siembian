/* ELF counterpart of kernel/eka/include/kernel/arm/bootstrap.lnk: the bootstrap is position independent, linked at 0. */
ENTRY(ResetEntry)

SECTIONS {
	. = 0x00000000;
	.text ALIGN(0x40) : {
		*(.text) *(.rdata)
	}
	/DISCARD/ : { *(.data) *(.bss) }
}
