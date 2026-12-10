#!/bin/sh
# Build the TextShell ROM image of the board variant (BOARD, tools/board.sh) with rombuild and write the fullflash:
# the ROM in the firmware area of the phone's fullflash SIMBA_BASE_FULLFLASH, whose bootcore starts it.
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
OUT="$PWD/build/rom"
mkdir -p "$OUT"
sed "s/^romsize=.*/romsize=$ROM_SIZE/" "$VARIANT_DIR/rom/textshell.oby" | cat - "$VARIANT_DIR/rom/system.oby" \
	> "$OUT/textshell.oby"
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$OUT/textshell.oby"
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$OUT/$VARIANT.img" "$IMAGE" --flash-size "$FLASH_SIZE" \
	--rom-size "$ROM_SIZE"
echo "built $IMAGE"
