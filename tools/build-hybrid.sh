#!/bin/sh
# Build the N73 or E50 hybrid with rombuild, the Siemens base port and the donor's S60 user side.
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
server=donor
standalone=
production=
tests=
if [ "$#" -eq 1 ] && [ "$1" = --rm170-tests ]; then
	tests=yes
	set -- --rm170
fi
e2e=
if [ "$#" -eq 1 ] && [ "$1" = --rm170-e2e ]; then
	e2e=yes
	set -- --rm170
fi
if [ "$#" -eq 1 ] && [ "$1" = --rm170 ]; then
	production=yes
	server=simba
	standalone=--standalone
	SIMBA_AUDIO_TEST_DIR=build/hybrid-rm170${tests:+-tests}${e2e:+-e2e}
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-donor ]; then
	set -- --rm170
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-simba ]; then
	server=simba
	standalone=--standalone
	set -- --rm170
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-native ]; then
	standalone=--standalone
	set -- --rm170
fi
include=build/epoc32/include
if [ -n "$standalone" ]; then
	. tools/audio-build.sh
	include="$testdir/include"
	mkdir -p "$include"
	python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp.mmp" "$VARIANT_DIR/isi.mmp"
else
	unset SIMBA_AUDIO_TEST_DIR
fi
COMPSUPP=symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka/compsupp/eabi
ROM="$VARIANT_DIR/rom"
python3 tools/brf6150.py "$SIMBA_BASE_FULLFLASH" "$include/brf6150.inc"
python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$VARIANT_DIR/btpower.mmp"
python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" baseport/drivers/bt/hci.mmp
if [ "$#" -eq 1 ] && { [ "$1" = --rm170 ] || [ "$1" = --rm170-48k ]; }; then
	native=--rm170-native
	if [ "$server" = simba ]; then native=; fi
	if [ -n "$standalone" ]; then
		python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/aamdaifdriver.mmp"
	fi
	if [ "$1" = --rm170-48k ]; then
		native=--rm170-amr
		set -- --rm170
	fi
	NAME="hybrid-${1#--}${tests:+-tests}${e2e:+-e2e}"
	OUT="${SIMBA_AUDIO_TEST_DIR:-$PWD/build/$NAME}"
	DONOR="$OUT/donor"
	python3 tools/donor-extract.py --rm170 "$SIMBA_DONOR" "$DONOR"
	if [ "$MEMORY" = 16m ]; then
		ROM_SIZE=0x3680000
	fi
	CORE_SIZE=0x1A30000
	cp "$ROM/estart.txt" "$OUT/estart.txt"
	echo "Z: 2  EROFS Rofs 0 FS_COMPOSITE" >> "$OUT/estart.txt"
	startup=s60start
	if [ -n "$tests" ]; then startup=e32strt; fi
	sed -e "s|/e32strt.exe|/$startup.exe|" -e "s|$ROM/estart.txt|$OUT/estart.txt|" "$ROM/system.oby" > "$OUT/files.oby"
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/s60ekdata.mmp"
	cat "$ROM/rm170.oby" >> "$OUT/files.oby"
	tools/build-usbphonet.sh
	usbcsc=symbian/oss.FCL.sf.os.kernelhwsrv/kernel/eka/drivers/usbcsc
	fs=symbian/oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" -I "$fs/group" baseport/drivers/s60start/s60start.mmp
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" baseport/drivers/s60start/simstore.mmp baseport/drivers/s60start/slider.mmp
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$usbcsc/usbcsc_bil.mmp"
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" -I "$fs/smassstorage" -I "$fs/group" "$fs/smassstorage/smassstorage.mmp"
	printf '%s\n' 'file= build/epoc32/release/armv5/urel/slider.exe \sys\bin\slider.exe' >> "$OUT/files.oby"
	printf '%s\n' 'file= build/epoc32/release/armv5/urel/simstore.exe \sys\bin\simstore.exe' >> "$OUT/files.oby"
	python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" baseport/drivers/camera/ecam.mmp
	printf '%s\n' 'file= build/epoc32/release/armv5/urel/ecam.dll \sys\bin\ecam.dll' >> "$OUT/files.oby"
	accel=baseport/drivers/s60display/accel
	python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$accel/scdv.mmp"
	set -- $native --rofs "$DONOR/rofs.img" --keep-both scdv.dll --share scdv.dll "$accel/donor.def" "$accel/scdvu.def"
elif [ "$#" -eq 0 ]; then
	NAME=hybrid
	DONOR="$PWD/build/donor"
	OUT="$PWD/build/$NAME"
	mkdir -p "$OUT"
	[ -f "$DONOR/core.rom" ] || python3 tools/donor-extract.py "$SIMBA_DONOR" "$DONOR"
	python3 tools/donor-obey.py "$DONOR" --skip "[A000028F].rsc" --skip usbuinotif.dll --wsini "$OUT/Wsini.ini" --ecom "$OUT/ecom.spi" \
		> "$OUT/donor.oby"
	CORE_SIZE=0x1500000
	cat "$ROM/system.oby" "$OUT/donor.oby" > "$OUT/files.oby"
	set -- --drop usbuinotif.dll --drop drmbb5keystorage.dll
else
	echo "usage: tools/build-hybrid.sh [--rm170 | --rm170-tests | --rm170-e2e | --rm170-donor | --rm170-48k | --rm170-native | --rm170-simba]" >&2
	exit 1
fi
python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp/controller.mmp"
printf '%s\n' 'file= build/epoc32/release/armv5/urel/baemmfmidicontroller.dll \sys\bin\BAEMmfMidiController.dll' >> "$OUT/files.oby"
if [ "$server" = simba ]; then
	python3 tools/devsound-coefficients.py > "$include/devsound-coefficients.inc"
	python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" baseport/drivers/s60devsound/server.mmp baseport/drivers/s60devsound/mixer.mmp baseport/drivers/s60devsound/input.mmp baseport/drivers/s60devsound/mp3.mmp
	printf '%s\n' "file= $OUT/urel/mp3audioplaycontrollerplugin.dll \\sys\\bin\\MP3AudioPlayControllerPlugin.DLL" >> "$OUT/files.oby"
	set -- "$@" --rename-donor MP3AudioPlayControllerPlugin.dll NokiaMp3Controller.dll
	printf '%s\n' "file= $OUT/urel/devsoundaudioinput.dll \\sys\\bin\\DevSoundAudioInput.dll" >> "$OUT/files.oby"
	printf '%s\n' "file= $OUT/urel/mmfdevsoundserver.dll \\sys\\bin\\MmfDevSoundServer.dll" >> "$OUT/files.oby"
	printf '%s\n' "file= $OUT/urel/simbaplayback.exe \\sys\\bin\\simbaplayback.exe" >> "$OUT/files.oby"
fi
printf '%s\n' 'device[0x09880001]= build/epoc32/release/armv5/urel/btpower.ldd \sys\bin\btpower.ldd' >> "$OUT/files.oby"
printf '%s\n' 'file= build/epoc32/release/armv5/urel/hci.dll \sys\bin\hci.dll' >> "$OUT/files.oby"
if [ -n "$tests" ]; then
	. tools/hybrid-tests.sh
fi
if [ -n "$e2e" ]; then
	. tools/hybrid-e2e.sh
fi
OURS_SIZE=$(printf "0x%X" $((ROM_SIZE - CORE_SIZE)))
OURS_BASE=$(printf "0x%X" $((0xF8000000 + CORE_SIZE)))
sed -e "s/^romsize=.*/romsize=$OURS_SIZE/" -e "s/^romlinearbase=.*/romlinearbase=$OURS_BASE/" \
	-e "s|^romname=.*|romname=$OUT/ours.img|" \
	-e "/^romchecksum=/r $OUT/files.oby" "$ROM/hybrid.oby" > "$OUT/ours.oby"
if [ -n "$standalone" ]; then
	sed -E -i "s@build/epoc32/release/armv5/urel/(_sg2_dsp.dll|_sg2_isi.dll|aamdaifdriver.ldd|btpower.ldd|ecam.dll|hci.dll|scdv.dll|baemmfmidicontroller.dll)@$OUT/urel/\\1@g" "$OUT/ours.oby"
fi
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$OUT/ours.oby"
python3 tools/romlink.py "$DONOR/core.rom" "$OUT/ours.img" "$OUT/hybrid.img" --keep-both drtaeabi.dll \
	--keep-both scppnwdl.dll "$@" --share drtaeabi.dll "$COMPSUPP/drtaeabiu.def" "$COMPSUPP/drtaeabi_gcceu.def"
if [ "$server" = simba ]; then
	python3 tools/check-devsound-image.py "$OUT/hybrid.img"
fi
flash="build/simba-$NAME-$IMAGE_NAME.bin"
if [ -n "$standalone" ] && [ -z "$production" ]; then
	flash="$OUT/test.bin"
	rm -f "$flash.esn"
fi
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$OUT/hybrid.img" "$flash" \
	--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
echo "built $flash"
