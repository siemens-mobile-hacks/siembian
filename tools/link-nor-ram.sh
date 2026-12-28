#!/bin/sh
# Link the NOR flash code of baseport/pmb8876/nor_ram.mmp with the compiler functions it needs into one object whose
# code and constants all lie in the data section, which the kernel copies to RAM. The build fails when this code needs
# anything else from the ROM than the NorRom* functions, which it calls only while the flash is readable.
set -eu
cd "$(dirname "$0")/.."
RELEASE=build/epoc32/release/armv5/urel
OBJ=build/obj/nor_ram
CODE="$OBJ/nor_code.o"
LIB="$RELEASE/nor_ram.lib"
FLAGS="-march=armv5t -marm -mfloat-abi=soft"

mkdir -p "$OBJ"
rm -f "$LIB"
cat > "$OBJ/nor_ram.ld" <<'LD'
SECTIONS {
	.data.nor_ram : {
		NorRamStart = .;
		*(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.* COMMON)
		. = ALIGN(4);
		NorRamEnd = .;
	}
	/DISCARD/ : { *(.comment .note.* .ARM.exidx* .ARM.extab*) }
}
LD
arm-none-eabi-ld -r --no-enum-size-warning --no-wchar-size-warning -T "$OBJ/nor_ram.ld" -o "$CODE" \
	--whole-archive "$RELEASE/nor_code.lib" --no-whole-archive \
	"$(arm-none-eabi-gcc $FLAGS -print-file-name=libc.a)" "$(arm-none-eabi-gcc $FLAGS -print-libgcc-file-name)"

outside=$(arm-none-eabi-nm -u "$CODE" | awk '$2 !~ /^NorRom/ { print $2 }')
if [ -n "$outside" ]; then
	echo "the NOR flash code calls the ROM:" $outside >&2
	exit 1
fi
arm-none-eabi-objcopy --set-section-flags .data.nor_ram=alloc,load,data,contents \
	--wildcard --keep-global-symbol='nor_*' --keep-global-symbol='NorRam*' "$CODE" "$LIB"
echo "built $LIB"
