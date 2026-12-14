#!/bin/sh
# Run after building bootstrap, kernel and user binaries for BOARD.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
: "${SIMBA_BASE_FULLFLASH:?Set SIMBA_BASE_FULLFLASH to the v45 fullflash for BOARD}"
case "${1:-}" in
	script) mmp="$VARIANT_DIR/dsp/test/script.mmp"; exe=audioscript ;;
	click) mmp=baseport/drivers/isi/test/click.mmp; exe=keyclick ;;
	*) echo "usage: tools/test-audio.sh script|click" >&2; exit 1 ;;
esac
testdir=$(mktemp -d build/audio-"$BOARD"-"$1".XXXXXX)
echo "$testdir"
rom="$VARIANT_DIR/rom"
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$mmp" > "$testdir/build.log" 2>&1 ||
	{ tail -30 "$testdir/build.log"; exit 1; }
sed -e "s/^romsize=.*/romsize=$ROM_SIZE/" -e "s@/eshell.exe@/$exe.exe@" \
	-e "s|^romname=.*|romname=$testdir/test.img|" "$rom/textshell.oby" > "$testdir/test.oby"
cat "$rom/system.oby" >> "$testdir/test.oby"
build/hosttools/rombuild -logfile="$testdir/rombuild.log" "$testdir/test.oby" > "$testdir/rom.log" 2>&1 ||
	{ tail -20 "$testdir/rom.log"; exit 1; }
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$testdir/test.img" "$testdir/test.bin" \
	--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
python3 tools/check-audio.py "$testdir" "$1"
