#!/bin/sh
# Build the EKA2 bootstrap for PMB8876 the way kernel/eka/extension/bootstrap.mk does it for GCC: convert the
# headers with h2inc.pl and the RVCT sources with armasm2as.pl, assemble with GNU as and link at address 0.
# BOARD (tools/board.sh) selects the variant and the board configuration.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
E32UTIL="$PWD/symbian/oss.FCL.sftools.dev.build/sbsv1/abld/e32util"
EKA="$PWD/symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka"
BOOTSTRAP="$PWD/$VARIANT_DIR/bootstrap"
OUT="${OUT:-$PWD/build/bootstrap}"
MEMMODEL=moving
mkdir -p "$OUT"

for header in "$EKA/include/e32rom.h" "$EKA/include/kernel/kernboot.h" "$EKA/include/kernel/arm/bootdefs.h" \
		"$EKA/include/memmodel/epoc/$MEMMODEL/arm/mmboot.h"; do
	perl -I"$E32UTIL" "$E32UTIL/h2inc.pl" "$header" "$OUT/$(basename "$header" .h).ginc" AS > /dev/null
done
for include in "$EKA/include/kernel/arm/bootcpu.inc" "$EKA/include/kernel/arm/bootmacro.inc" \
		"$BOOTSTRAP/config.inc" "$BOOTSTRAP/pmb8876.inc" "$BOOTSTRAP/custom_vectors.inc"; do
	perl -I"$E32UTIL" "$E32UTIL/armasm2as.pl" "$include" "$OUT/$(basename "$include" .inc).ginc"
done
perl -I"$E32UTIL" "$E32UTIL/armasm2as.pl" "$PWD/$BOARD_CONFIG" "$OUT/board.ginc"

objects=""
for source in "$EKA/kernel/arm/bootmain.s" "$EKA/kernel/arm/bootcpu.s" "$EKA/kernel/arm/bootutils.s" \
		"$BOOTSTRAP/pmb8876.s"; do
	name="$(basename "$source" .s)"
	perl -I"$E32UTIL" "$E32UTIL/armasm2as.pl" "$source" "$OUT/$name.ss"
	arm-none-eabi-as -mcpu=arm926ej-s -I"$OUT" --defsym CFG_MMMoving=1 --defsym USE_CXSF=1 --defsym GNU_ASM=1 \
		-o "$OUT/$name.o" "$OUT/$name.ss"
	objects="$objects $OUT/$name.o"
done

# shellcheck disable=SC2086
arm-none-eabi-ld -T "$BOOTSTRAP/bootstrap.ld" -Map "$OUT/bootstrap.map" -o "$OUT/bootstrap.elf" $objects
arm-none-eabi-objcopy -O binary "$OUT/bootstrap.elf" "$OUT/bootstrap.bin"
echo "$BOARD" > "$OUT/board"
echo "built $OUT/bootstrap.bin ($(wc -c < "$OUT/bootstrap.bin") bytes)"
