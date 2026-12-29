#!/bin/sh
# Build the low-level test image: TextShell with every test of tests/ll and the runner that starts them. The image
# build/rom/tests.img starts from RAM; the fullflash build/simba-tests.bin holds the same files for a start from NOR. C:
# begins after the ROM, so a filler keeps it small enough for a test to format.
# Build the bootstrap, the kernel and the user side first.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
if [ "$VARIANT" != sg2 ] || [ "$(cat build/bootstrap/board 2>/dev/null)" != "$VARIANT" ]; then
	echo "the test image needs build/bootstrap built for sg2: run tools/build-bootstrap.sh first" >&2
	exit 1
fi
if [ ! -f "${SIMBA_BASE_FULLFLASH:-}" ]; then
	echo "SIMBA_BASE_FULLFLASH must name the phone's 64 MB fullflash (bootcore, BCORE, EEPROM)" >&2
	exit 1
fi
RELEASE=build/epoc32/release/armv5/urel
ROM=build/rom
RAM_ROM_SIZE=0x300000
mkdir -p "$ROM"

DONOR=baseport/drivers/s60import/donor
python3 tools/mmpbuild.py build $DONOR/fbscli.mmp
python3 tools/mmpbuild.py stub $DONOR/fbscli.mmp
python3 tools/brf6150.py "$SIMBA_BASE_FULLFLASH" build/epoc32/include/brf6150.inc
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/btpower.mmp" baseport/drivers/bt/hci.mmp \
	baseport/drivers/camera/ecam.mmp
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" tests/runner/testrunner.mmp tests/ll/*/*.mmp
printf 'testrunner.exe\r\n' > "$ROM/autoexec.bat"
: > "$ROM/tests.txt"
{
	echo "extension[0x09880001]= $RELEASE/_sg2_audioengine.dll \\sys\\bin\\audioengine.dll"
	echo "extension[0x09880001]= $RELEASE/_sg2_isi.dll \\sys\\bin\\isi.dll"
	echo "device[0x09880001]= $RELEASE/audiostream.ldd \\sys\\bin\\audiostream.ldd"
	echo "device[0x09880001]= $RELEASE/aamdaifdriver.ldd \\sys\\bin\\AAMdaifDriver.ldd"
	echo "extension[0x09880001]= $RELEASE/_sg2_usbcc.dll \\sys\\bin\\usbcc.dll"
	echo "device[0x09880001]= $RELEASE/usbc.ldd \\sys\\bin\\eusbc.ldd"
	echo "device[0x09880001]= $RELEASE/btpower.ldd \\sys\\bin\\btpower.ldd"
	echo "file= $RELEASE/hci.dll \\sys\\bin\\hci.dll"
	echo "file= $RELEASE/ecam.dll \\sys\\bin\\ecam.dll"
	# Only viewfinder bitmaps need the bitmap server of S60; no test here asks for them.
	echo "file= build/donor-stubs/urel/fbscli.dll \\sys\\bin\\fbscli.dll"
} > "$ROM/tests-files.oby"
for mmp in tests/ll/*/d_*.mmp; do
	name="$(basename "$mmp" .mmp)"
	echo "device[0x09880001]= $RELEASE/$name.ldd \\sys\\bin\\$name.ldd" >> "$ROM/tests-files.oby"
done
for mmp in tests/ll/*/t_*.mmp; do
	name="$(basename "$mmp" .mmp)"
	echo "$name" >> "$ROM/tests.txt"
	echo "file= $RELEASE/$name.exe \\sys\\bin\\$name.exe" >> "$ROM/tests-files.oby"
done
{
	sed -e "s|^romname=.*|romname=$ROM/tests.img|" -e "s/^romsize=.*/romsize=$RAM_ROM_SIZE/" \
		"$VARIANT_DIR/rom/textshell.oby"
	sed "s|$VARIANT_DIR/rom/estart.txt|tests/rom/estart.txt|" "$VARIANT_DIR/rom/system.oby"
	cat "$ROM/tests-files.oby"
	cat <<END
time= 01/01/2001 00:00:00
file= $RELEASE/testrunner.exe \\sys\\bin\\testrunner.exe
data= $ROM/tests.txt \\tests\\tests.txt
data= $ROM/autoexec.bat \\autoexec.bat
END
} > "$ROM/tests.oby"
truncate -s $((ROM_SIZE - RAM_ROM_SIZE)) "$ROM/filler.bin"
{
	sed -e "s|^romname=.*|romname=$ROM/tests-nor.img|" -e "s/^romsize=.*/romsize=$ROM_SIZE/" "$ROM/tests.oby"
	echo "data= $ROM/filler.bin \\tests\\filler.bin"
} > "$ROM/tests-nor.oby"
build/hosttools/rombuild -logfile="$ROM/tests.log" "$ROM/tests.oby"
build/hosttools/rombuild -logfile="$ROM/tests-nor.log" "$ROM/tests-nor.oby"
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$ROM/tests-nor.img" build/simba-tests.bin \
	--rom-size "$ROM_SIZE"
echo "built $ROM/tests.img and build/simba-tests.bin"
