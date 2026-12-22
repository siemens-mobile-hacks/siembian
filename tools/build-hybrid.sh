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
audio_test=
standalone=
if [ "${1:-}" = --rm170-position-test ]; then
	[ "$#" -le 2 ] || { echo "expected at most one position test variant" >&2; exit 1; }
	audio_test=position
	standalone=--standalone
	rate=44100
	bitrate=128k
	position_mixer=--rm170
	case "${2:-44100}" in
		44100) ;;
		48000) rate=48000 ;;
		64k) bitrate=64k ;;
		original) position_mixer=--rm170-48k ;;
		*) echo "expected 44100, 48000, 64k or original" >&2; exit 1 ;;
	esac
	set -- "$position_mixer"
fi
include=build/epoc32/include
if [ "$#" -eq 1 ] && { [ "$1" = --rm170-native ] || [ "$1" = --rm170-native-test ]; }; then
	if [ "$1" = --rm170-native-test ]; then audio_test=native; fi
	standalone=--standalone
	set -- --rm170
fi
case "${1:-}" in
	--rm170-midi|--rm133-midi) audio_test=midi ;;
	--rm170-smf|--rm133-smf) audio_test=smf ;;
esac
if [ -n "$standalone" ] || { [ -n "$audio_test" ] && [ -n "${SIMBA_AUDIO_TEST_DIR:-}" ]; }; then
	. tools/audio-build.sh
	standalone=--standalone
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
if [ "$#" -eq 1 ] && {
	[ "$1" = --rm170 ] || [ "$1" = --rm170-48k ] || [ "$1" = --rm170-midi ] || [ "$1" = --rm170-smf ] || [ "$1" = --rm170-test ] || [ "$1" = --rm170-bt ] || [ "$1" = --rm170-power ] || [ "$1" = --rm170-sd ] || [ "$1" = --rm170-ecam ]
}; then
	native=--rm170-native
	if [ -n "$standalone" ]; then
		python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/aamdaifdriver.mmp"
	fi
	if [ "$1" = --rm170-48k ]; then
		native=--rm170-amr
		set -- --rm170
	fi
	NAME="hybrid-${1#--}"
	OUT="${SIMBA_AUDIO_TEST_DIR:-$PWD/build/$NAME}"
	DONOR="$OUT/donor"
	python3 tools/donor-extract.py --rm170 "$SIMBA_DONOR" "$DONOR"
	if [ "$MEMORY" = 16m ]; then
		ROM_SIZE=0x3680000
	fi
	CORE_SIZE=0x1A30000
	cp "$ROM/estart.txt" "$OUT/estart.txt"
	echo "Z: 2  EROFS Rofs 0 FS_COMPOSITE" >> "$OUT/estart.txt"
	startup=e32strt
	if [ "$1" = --rm170-bt ] || { [ "$1" = --rm170 ] && [ -z "$audio_test" ]; }; then
		startup=s60start
	fi
	sed -e "s|/e32strt.exe|/$startup.exe|" -e "s|$ROM/estart.txt|$OUT/estart.txt|" "$ROM/system.oby" > "$OUT/files.oby"
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/s60ekdata.mmp"
	cat "$ROM/rm170.oby" >> "$OUT/files.oby"
	if [ "$startup" = s60start ]; then
		fs=symbian/oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" -I "$fs/group" baseport/drivers/s60start/s60start.mmp
	fi
	if [ "$startup" = s60start ] && [ "$1" = --rm170 ]; then
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" baseport/drivers/s60start/simstore.mmp baseport/drivers/s60start/slider.mmp
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/slider.exe \sys\bin\slider.exe' >> "$OUT/files.oby"
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/simstore.exe \sys\bin\simstore.exe' >> "$OUT/files.oby"
	fi
	if [ "$1" = --rm170-bt ]; then
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" baseport/drivers/bt/test/bttest.mmp
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/bttest.exe \sys\bin\bttest.exe' >> "$OUT/files.oby"
	fi
	python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" baseport/drivers/camera/ecam.mmp
	printf '%s\n' 'file= build/epoc32/release/armv5/urel/ecam.dll \sys\bin\ecam.dll' >> "$OUT/files.oby"
	if [ "$1" = --rm170-ecam ]; then
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/test/ecamtest.mmp"
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/ecamtest.exe \sys\bin\sysstart.exe heapmax=0x380000' >> "$OUT/files.oby"
	fi
	if [ "$1" = --rm170-power ] || [ "$1" = --rm170-sd ]; then
		test_name=${1#--rm170-}test
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/test/$test_name.mmp"
		printf '%s\n' "file= build/epoc32/release/armv5/urel/$test_name.exe \sys\bin\sysstart.exe" >> "$OUT/files.oby"
	fi
	if [ "$1" = --rm170-test ]; then
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" baseport/drivers/rofs/test/rofs.mmp
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/rofstest.exe \sys\bin\sysstart.exe' >> "$OUT/files.oby"
	fi
	accel=baseport/drivers/s60display/accel
	python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$accel/scdv.mmp"
	set -- $native --rofs "$DONOR/rofs.img" --keep-both scdv.dll --share scdv.dll "$accel/donor.def" "$accel/scdvu.def"
elif [ "$#" -eq 0 ] || { [ "$#" -eq 1 ] && [ -n "$audio_test" ]; }; then
	NAME=hybrid
	if [ -n "$audio_test" ]; then NAME="hybrid-${1#--}"; fi
	DONOR="$PWD/build/donor"
	OUT="${SIMBA_AUDIO_TEST_DIR:-$PWD/build/$NAME}"
	mkdir -p "$OUT"
	[ -f "$DONOR/core.rom" ] || python3 tools/donor-extract.py "$SIMBA_DONOR" "$DONOR"
	python3 tools/donor-obey.py "$DONOR" --skip "[A000028F].rsc" --skip usbuinotif.dll --wsini "$OUT/Wsini.ini" --ecom "$OUT/ecom.spi" \
		> "$OUT/donor.oby"
	CORE_SIZE=0x1500000
	cat "$ROM/system.oby" "$OUT/donor.oby" > "$OUT/files.oby"
	set -- --drop usbuinotif.dll --drop drmbb5keystorage.dll
else
	echo "usage: tools/build-hybrid.sh [--rm133-midi | --rm133-smf | --rm170 | --rm170-48k | --rm170-native | --rm170-native-test | --rm170-position-test [44100|48000|64k|original] | --rm170-midi | --rm170-smf | --rm170-test | --rm170-bt | --rm170-power | --rm170-sd | --rm170-ecam]" >&2
	exit 1
fi
python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp/controller.mmp"
printf '%s\n' 'file= build/epoc32/release/armv5/urel/baemmfmidicontroller.dll \sys\bin\BAEMmfMidiController.dll' >> "$OUT/files.oby"
if [ -n "$audio_test" ]; then
	case "$audio_test" in
		midi) test_mmp=mmf; test_exe=mmfmidi ;;
		smf) test_mmp=smf; test_exe=smfaudio ;;
		position)
			test_mmp=position
			test_exe=positionaudio
			marker="500+100*floor(t)+if(between(t\,17\,17.1)\,1000\,0)"
			ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=0.1*sin(2*PI*($marker)*t):s=$rate:d=24" \
				-ac 2 -b:a "$bitrate" "$OUT/tone.mp3"
			tail="0.125*sin(2*PI*if(lt(t\,0.1)\,1000\,if(lt(t\,1.9)\,1800\,2600))*t)"
			ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=$tail:s=48000:d=2" -ac 2 -b:a 128k "$OUT/high.mp3"
			ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=$tail:s=48000:d=2" -af apad=pad_dur=0.25 -ac 2 -b:a 128k "$OUT/peer.mp3"
			for file in tone.mp3 high.mp3 peer.mp3; do
				printf '%s\n' "data= $OUT/$file \resource\\$file" >> "$OUT/files.oby"
			done
			;;
		native)
			test_mmp=native
			test_exe=nativeaudio
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1000:sample_rate=44100:duration=6" -ac 2 -b:a 128k "$OUT/tone.mp3"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1600:sample_rate=48000:duration=0.21" "$OUT/alert.wav"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1200:sample_rate=8000:duration=0.21" "$OUT/voice.wav"
			printf 'MThd\000\000\000\006\000\000\000\001\000dMTrk\000\000\000\020\000\300\050\000\220Ed\206\100\200E\000\000\377/\000' > "$OUT/long.mid"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1800:sample_rate=48000:duration=2" -ac 2 -b:a 128k "$OUT/high.mp3"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1400:sample_rate=44100:duration=1" -ac 2 -b:a 128k "$OUT/peer.mp3"
			for file in tone.mp3 high.mp3 peer.mp3 voice.wav alert.wav long.mid; do
				printf '%s\n' "data= $OUT/$file \resource\\$file" >> "$OUT/files.oby"
			done
			;;
	esac
	python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp/test/$test_mmp.mmp"
	printf '%s\n' 'file= build/epoc32/release/armv5/urel/'"$test_exe"'.exe \sys\bin\sysstart.exe' >> "$OUT/files.oby"
fi
if [ -n "$audio_test" ] && [ "$audio_test" != position ]; then
	if [ "$audio_test" = native ]; then
		# A4 then E5, 500 ms per note.
		printf 'MThd\000\000\000\006\000\000\000\001\000dMTrk\000\000\000\024\000\220E\177d\200E\000\000\220L\177d\200L\000\000\377/\000' > "$OUT/simbatest.mid"
	elif [ "$audio_test" = smf ]; then
		# Sustain A4 across the live balance change with GM violin.
		printf 'MThd\000\000\000\006\000\000\000\001\000dMTrk\000\000\000\017\000\300\050\000\220Edd\200E\000\000\377/\000' > "$OUT/simbatest.mid"
	else
		printf 'MThd\000\000\000\006\000\000\000\001\000dMTrk\000\000\000\014\000\220Edd\200E\000\000\377/\000' > "$OUT/simbatest.mid"
	fi
	printf '%s\n' "data= $OUT/simbatest.mid \resource\simbatest.mid" >> "$OUT/files.oby"
fi
printf '%s\n' 'device[0x09880001]= build/epoc32/release/armv5/urel/btpower.ldd \sys\bin\btpower.ldd' >> "$OUT/files.oby"
printf '%s\n' 'file= build/epoc32/release/armv5/urel/hci.dll \sys\bin\hci.dll' >> "$OUT/files.oby"
OURS_SIZE=$(printf "0x%X" $((ROM_SIZE - CORE_SIZE)))
OURS_BASE=$(printf "0x%X" $((0xF8000000 + CORE_SIZE)))
sed -e "s/^romsize=.*/romsize=$OURS_SIZE/" -e "s/^romlinearbase=.*/romlinearbase=$OURS_BASE/" \
	-e "s|^romname=.*|romname=$OUT/ours.img|" \
	-e "/^romchecksum=/r $OUT/files.oby" "$ROM/hybrid.oby" > "$OUT/ours.oby"
if [ -n "$standalone" ]; then
	sed -E -i "s@build/epoc32/release/armv5/urel/(_sg2_dsp.dll|_sg2_isi.dll|aamdaifdriver.ldd|btpower.ldd|ecam.dll|hci.dll|scdv.dll|baemmfmidicontroller.dll|positionaudio.exe|nativeaudio.exe|mmfmidi.exe|smfaudio.exe)@$OUT/urel/\\1@g" "$OUT/ours.oby"
fi
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$OUT/ours.oby"
python3 tools/romlink.py "$DONOR/core.rom" "$OUT/ours.img" "$OUT/hybrid.img" --keep-both drtaeabi.dll \
	--keep-both scppnwdl.dll "$@" --share drtaeabi.dll "$COMPSUPP/drtaeabiu.def" "$COMPSUPP/drtaeabi_gcceu.def"
flash="build/simba-$NAME-$IMAGE_NAME.bin"
if [ -n "$standalone" ]; then
	flash="$OUT/test.bin"
	rm -f "$flash.esn"
fi
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$OUT/hybrid.img" "$flash" \
	--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
echo "built $flash"
if [ "$audio_test" = native ]; then
	exec python3 tools/check-audio.py "$OUT" native
fi
if [ "$audio_test" = position ]; then
	if [ "$position_mixer" = --rm170-48k ]; then rate=48000; fi
	exec python3 tools/check-audio.py "$OUT" position "$rate"
fi
