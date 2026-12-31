#!/bin/sh
# Build the RM-170 hybrid with rombuild, the Siemens base port and the donor's S60 user side.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
tests=
e2e=
case "$*" in
	"") ;;
	--tests) tests=yes ;;
	--e2e) e2e=yes ;;
	*) echo "usage: tools/build-hybrid.sh [--tests | --e2e]" >&2; exit 1 ;;
esac
if [ "$(cat build/bootstrap/board 2>/dev/null)" != "$VARIANT" ]; then
	echo "build/bootstrap/bootstrap.bin is not built for $VARIANT: run tools/build-bootstrap.sh first" >&2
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

ROM_SIZE=0x3680000
CORE_SIZE=0x1A30000
NAME="hybrid-rm170${tests:+-tests}${e2e:+-e2e}"
SIMBA_AUDIO_TEST_DIR="build/$NAME"
. tools/audio-build.sh
OUT="$SIMBA_AUDIO_TEST_DIR"
DONOR="$OUT/donor"
ROM="$VARIANT_DIR/rom"
RELEASE=build/epoc32/release/armv5/urel
KERNELHWSRV=symbian/oss.FCL.sf.os.kernelhwsrv
COMPSUPP="$KERNELHWSRV/kernel/eka/compsupp/eabi"
USBCSC="$KERNELHWSRV/kernel/eka/drivers/usbcsc"
FILESERVER="$KERNELHWSRV/userlibandfileserver/fileserver"
ACCEL=baseport/drivers/s60display/accel
DEVSOUND=baseport/drivers/s60devsound
START=baseport/drivers/s60start
IMPORT=baseport/drivers/s60import/donor
mkdir -p "$OUT/include"

python3 tools/mmpbuild.py build "$IMPORT"/*.mmp
python3 tools/mmpbuild.py stub "$IMPORT"/*.mmp
python3 tools/mmpbuild.py build baseport/drivers/s60import/ecom/registrations.mmp
python3 tools/brf6150.py "$SIMBA_BASE_FULLFLASH" "$OUT/include/brf6150.inc"
python3 tools/devsound-coefficients.py > "$OUT/include/devsound-coefficients.inc"
python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp.mmp" "$VARIANT_DIR/audioengine.mmp" \
	"$VARIANT_DIR/audiostream.mmp" "$VARIANT_DIR/isi.mmp" "$VARIANT_DIR/btpower.mmp" \
	baseport/drivers/bt/hci.mmp "$VARIANT_DIR/aamdaifdriver.mmp" \
	baseport/drivers/camera/ecam.mmp "$ACCEL/scdv.mmp" "$VARIANT_DIR/dsp/controller.mmp" \
	"$DEVSOUND/server.mmp" "$DEVSOUND/mixer.mmp" "$DEVSOUND/input.mmp" "$DEVSOUND/mp3.mmp"
tools/build-usbphonet.sh
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" -I "$FILESERVER/group" "$START/s60start.mmp"
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/s60ekdata.mmp" "$START/simstore.mmp" \
	"$START/slider.mmp" "$USBCSC/usbcsc_bil.mmp"
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" -I "$FILESERVER/smassstorage" -I "$FILESERVER/group" \
	"$FILESERVER/smassstorage/smassstorage.mmp"

# The plugins of the programs in rm170-remove.txt. The core ROM keeps the files of the first four.
removed_plugins="CfmwPocSrv PoCUiAiwPlugin PoCUiEComPlugin TeamUiAppPocPlugin
	PoCAdapter PocController PoCEngine PoCEngineResolver PoCIntegrationPlugin PoCSIPClientResolver
	imclient ImLauncher IMPSIPCIRWATCHER IMPSPUSHHANDLER PEngAOPlugin PEngOpenPresence
	102055EC CatRcgzr T9Bulgarian T9German T9Romanian T9Ukrainian"
python3 tools/donor-extract.py "$SIMBA_DONOR" "$ROM/rm170-remove.txt" "$ROM/rm170-in-place.txt" "$DONOR"
# shellcheck disable=SC2046,SC2086
python3 tools/ecom-register.py "$DONOR/rofs.img" BAEMmfMidiController BAEMmfStructuredFormat nsmlobexdmplugin \
	$(printf -- '--remove %s ' $removed_plugins)
cp "$ROM/estart.txt" "$OUT/estart.txt"
echo "Z: 2  EROFS Rofs 0 FS_COMPOSITE" >> "$OUT/estart.txt"
startup=s60start
if [ -n "$tests" ]; then startup=e32strt; fi
{
	sed -e "s|/e32strt.exe|/$startup.exe|" -e "s|$ROM/estart.txt|$OUT/estart.txt|" "$ROM/system.oby"
	cat "$ROM/rm170.oby"
	cat <<END
file= $RELEASE/slider.exe \\sys\\bin\\slider.exe
file= $RELEASE/simstore.exe \\sys\\bin\\simstore.exe
file= $OUT/urel/ecam.dll \\sys\\bin\\ecam.dll
file= $OUT/urel/baemmfmidicontroller.dll \\sys\\bin\\BAEMmfMidiController.dll
file= $OUT/urel/mp3audioplaycontrollerplugin.dll \\sys\\bin\\MP3AudioPlayControllerPlugin.DLL
file= $OUT/urel/devsoundaudioinput.dll \\sys\\bin\\DevSoundAudioInput.dll
file= $OUT/urel/mmfdevsoundserver.dll \\sys\\bin\\MmfDevSoundServer.dll
file= $OUT/urel/simbaplayback.exe \\sys\\bin\\simbaplayback.exe
device[0x09880001]= $OUT/urel/btpower.ldd \\sys\\bin\\btpower.ldd
file= $OUT/urel/hci.dll \\sys\\bin\\hci.dll
END
	for mmp in "$IMPORT"/*.mmp; do
		name="$(basename "$mmp" .mmp)"
		echo "file= build/donor-stubs/urel/$name.dll \\donor\\$name.dll"
	done
} > "$OUT/files.oby"
if [ -n "$tests" ]; then
	. tools/hybrid-tests.sh
fi
if [ -n "$e2e" ]; then
	. tools/hybrid-e2e.sh
fi
OURS_SIZE=$(printf "0x%X" $((ROM_SIZE - CORE_SIZE)))
OURS_BASE=$(printf "0x%X" $((0xF8000000 + CORE_SIZE)))
sed -E -e "s/^romsize=.*/romsize=$OURS_SIZE/" -e "s/^romlinearbase=.*/romlinearbase=$OURS_BASE/" \
	-e "s|^romname=.*|romname=$OUT/ours.img|" -e "/^romchecksum=/r $OUT/files.oby" "$ROM/hybrid.oby" |
	sed -E "s@$RELEASE/(_sg2_dsp.dll|_sg2_audioengine.dll|_sg2_isi.dll|audiostream.ldd|aamdaifdriver.ldd|scdv.dll)@$OUT/urel/\\1@g" > "$OUT/ours.oby"
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$OUT/ours.oby"
python3 tools/romlink.py "$DONOR/core.rom" "$OUT/ours.img" "$OUT/hybrid.img" --rofs "$DONOR/rofs.img" \
	--in-place "$DONOR/in-place" \
	--keep-both drtaeabi.dll --keep-both scppnwdl.dll --keep-both scdv.dll \
	--share scdv.dll "$ACCEL/donor.def" "$ACCEL/scdvu.def" \
	--share drtaeabi.dll "$COMPSUPP/drtaeabiu.def" "$COMPSUPP/drtaeabi_gcceu.def" \
	--rename-donor MP3AudioPlayControllerPlugin.dll NokiaMp3Controller.dll
python3 tools/check-devsound-image.py "$OUT/hybrid.img"
flash="build/simba-$NAME-$VARIANT.bin"
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$OUT/hybrid.img" "$flash" --rom-size "$ROM_SIZE"
echo "built $flash"
