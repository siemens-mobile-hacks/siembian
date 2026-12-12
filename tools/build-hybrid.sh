#!/bin/sh
# Build the hybrid ROM of the board variant (BOARD, tools/board.sh): the core ROM of a donor firmware (SIMBA_DONOR,
# the directory of its FPSX files, N73 RM-133 v4.0839.42) with our kernel side and base services, and the donor's
# ROFS and ROFX files; written into the phone's fullflash SIMBA_BASE_FULLFLASH as build/simba-hybrid-*.bin.
# Run tools/build-kernel.sh, tools/build-user.sh and tools/build-bootstrap.sh first.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
if [ "$(cat build/bootstrap/board 2>/dev/null)" != "$IMAGE_NAME" ]; then
	echo "build/bootstrap/bootstrap.bin is not built for $IMAGE_NAME: run tools/build-bootstrap.sh first" >&2
	exit 1
fi
if [ ! -f "${SIMBA_BASE_FULLFLASH:-}" ]; then
	echo "SIMBA_BASE_FULLFLASH must name the phone's 64 MB fullflash (bootcore, BCORE, EEPROM)" >&2
	exit 1
fi
if [ ! -d "${SIMBA_DONOR:-}" ]; then
	echo "SIMBA_DONOR must name the directory of the donor firmware's FPSX files" >&2
	exit 1
fi
DONOR="$PWD/build/donor"
OUT="$PWD/build/hybrid"
COMPSUPP=symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka/compsupp/eabi
mkdir -p "$OUT"
[ -f "$DONOR/core.rom" ] || python3 tools/donor-extract.py "$SIMBA_DONOR" "$DONOR"
python3 tools/donor-obey.py "$DONOR" --skip "[A000028F].rsc" --skip usbuinotif.dll --wsini "$OUT/Wsini.ini" \
	> "$OUT/donor.oby"
# Our part follows the donor's core ROM of 0x1500000 bytes at 0xF8000000 (romlinearbase in hybrid.oby)
OURS_SIZE=$(printf "0x%X" $((ROM_SIZE - 0x1500000)))
sed "s/^romsize=.*/romsize=$OURS_SIZE/" "$VARIANT_DIR/rom/hybrid.oby" | cat - "$VARIANT_DIR/rom/system.oby" \
	"$OUT/donor.oby" > "$OUT/ours.oby"
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$OUT/ours.oby"
python3 tools/romlink.py "$DONOR/core.rom" "$OUT/ours.img" "$OUT/hybrid.img" --keep-both drtaeabi.dll \
	--keep-both scppnwdl.dll --drop usbuinotif.dll --drop drmbb5keystorage.dll \
	--share drtaeabi.dll "$COMPSUPP/drtaeabiu.def" \
	"$COMPSUPP/drtaeabi_gcceu.def"
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$OUT/hybrid.img" "build/simba-hybrid-$IMAGE_NAME.bin" \
	--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
echo "built build/simba-hybrid-$IMAGE_NAME.bin"
