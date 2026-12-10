#!/bin/sh
# Build the TextShell ROM image of the board variant (BOARD, tools/board.sh) with rombuild and write the fullflash.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
if [ "$(cat build/bootstrap/board 2>/dev/null)" != "$BOARD" ]; then
	echo "build/bootstrap/bootstrap.bin is not built for $BOARD: run tools/build-bootstrap.sh first" >&2
	exit 1
fi
OUT="$PWD/build/rom"
mkdir -p "$OUT"
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$VARIANT_DIR/rom/textshell.oby"
python3 tools/mkflash.py "$OUT/$VARIANT.img" "build/simba-$BOARD.bin"
echo "built build/simba-$BOARD.bin"
