#!/bin/sh
# Build the EKA2 bootstrap for PMB8876 the way kernel/eka/extension/bootstrap.mk does it for GCC: convert the
# headers with h2inc.pl and the RVCT sources with armasm2as.pl, assemble with GNU as, compile the hardware set-up
# in C++ position independent and link at address 0. BOARD (tools/board.sh) selects the variant and the memory header.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
E32UTIL="$PWD/symbian/oss.FCL.sftools.dev.build/sbsv1/abld/e32util"
EKA="$PWD/symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka"
BOOTSTRAP="$PWD/$VARIANT_DIR/bootstrap"
ASSP="$PWD/baseport/pmb8876"
PMB887X_DEV="$PWD/third_party/pmb887x-dev/lib"
OUT="${OUT:-$PWD/build/bootstrap}"
MEMMODEL=moving
image=bootstrap
flags=
if [ "${1:-}" = --ram ]; then
	image=bootstrap-ram
	flags=-DSIMBA_RAM_BOOT
fi
mkdir -p "$OUT"

for header in "$EKA/include/e32rom.h" "$EKA/include/kernel/kernboot.h" "$EKA/include/kernel/arm/bootdefs.h" \
		"$EKA/include/memmodel/epoc/$MEMMODEL/arm/mmboot.h"; do
	perl -I"$E32UTIL" "$E32UTIL/h2inc.pl" "$header" "$OUT/$(basename "$header" .h).ginc" AS > /dev/null
done
for include in "$EKA/include/kernel/arm/bootcpu.inc" "$EKA/include/kernel/arm/bootmacro.inc" \
		"$BOOTSTRAP/config.inc" "$BOOTSTRAP/pmb8876.inc" "$BOOTSTRAP/custom_vectors.inc"; do
	perl -I"$E32UTIL" "$E32UTIL/armasm2as.pl" "$include" "$OUT/$(basename "$include" .inc).ginc"
done
perl -I"$E32UTIL" "$E32UTIL/h2inc.pl" "$PWD/$BOARD_CONFIG" "$OUT/board.ginc" AS > /dev/null

objects=""
for source in "$EKA/kernel/arm/bootmain.s" "$EKA/kernel/arm/bootcpu.s" "$EKA/kernel/arm/bootutils.s" \
		"$BOOTSTRAP/pmb8876.s"; do
	name="$(basename "$source" .s)"
	perl -I"$E32UTIL" "$E32UTIL/armasm2as.pl" "$source" "$OUT/$name.ss"
	arm-none-eabi-as -mcpu=arm926ej-s -I"$OUT" --defsym CFG_MMMoving=1 --defsym USE_CXSF=1 --defsym GNU_ASM=1 \
		-o "$OUT/$name.o" "$OUT/$name.ss"
	objects="$objects $OUT/$name.o"
done

for source in "$ASSP/bootstrap/pmb8876_init.cpp" "$BOOTSTRAP/$VARIANT"_init.cpp "$BOOTSTRAP/bootcore.cpp"; do
	name="$(basename "$source" .cpp)"
	arm-none-eabi-g++ -mcpu=arm926ej-s -marm -O2 -std=c++17 -Wall -Wextra -Werror -ffreestanding -fpic \
		-fno-exceptions -fno-rtti -fno-builtin -I"$ASSP/bootstrap" -I"$ASSP/inc" -I"$PMB887X_DEV" -I"$PMB887X_DEV/gen" \
		$flags -DBOARD_HEADER="\"$PWD/$BOARD_CONFIG\"" -c -o "$OUT/$name.o" "$source"
	objects="$objects $OUT/$name.o"
done

# shellcheck disable=SC2086
arm-none-eabi-ld -T "$BOOTSTRAP/bootstrap.ld" -Map "$OUT/$image.map" -o "$OUT/$image.elf" $objects \
	"$(arm-none-eabi-gcc -mcpu=arm926ej-s -marm -print-libgcc-file-name)"
arm-none-eabi-objcopy -O binary "$OUT/$image.elf" "$OUT/$image.bin"
if [ "$image" = bootstrap ]; then
	echo "$IMAGE_NAME" > "$OUT/board"
fi
echo "built $OUT/$image.bin ($(wc -c < "$OUT/$image.bin") bytes)"
