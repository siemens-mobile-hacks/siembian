#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export BOARD=siemens-e71
. tools/board.sh
: "${SIMBA_BASE_FULLFLASH:?Set SIMBA_BASE_FULLFLASH to an E71 fullflash}"
python3 tools/mmpbuild.py export "$VARIANT_DIR/bld.inf"
for mmp in baseport/pmb8876/kapmb8876.mmp baseport/pmb8876/i2c.mmp "$VARIANT_DIR/test/clocktest.mmp" "$VARIANT_DIR/camera.mmp" "$VARIANT_DIR/test/camerabus.mmp" "$VARIANT_DIR/test/cameratest.mmp"; do
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$mmp"
done
cat "$VARIANT_DIR/rom/textshell.oby" "$VARIANT_DIR/rom/system.oby" |
	sed 's|^romname=.*|romname=build/camera.img|' > build/camera.oby
printf '%s\n' 'extension[0x09880001]= build/epoc32/release/armv5/urel/_sg2_clocktest.dll \sys\bin\clocktest.dll' >> build/camera.oby
printf '%s\n' 'extension[0x09880001]= build/epoc32/release/armv5/urel/_sg2_camerabus.dll \sys\bin\camerabus.dll' >> build/camera.oby
printf 'cameratest.exe\r\n' > build/camera.bat
printf '%s\n' 'file= build/epoc32/release/armv5/urel/cameratest.exe \sys\bin\cameratest.exe heapmax=0x280000' 'data= build/camera.bat \autoexec.bat' >> build/camera.oby
build/hosttools/rombuild -logfile=build/camera-rom.log build/camera.oby
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" build/camera.img build/camera.bin --flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
exec python3 tools/test-ecam.py --driver
