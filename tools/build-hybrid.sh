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
server=donor
standalone=
production=
if [ "$#" -eq 1 ] && [ "$1" = --rm170 ]; then
	production=yes
	server=simba
	standalone=--standalone
	SIMBA_AUDIO_TEST_DIR=build/hybrid-rm170
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-donor ]; then
	set -- --rm170
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-simba ]; then
	server=simba
	standalone=--standalone
	set -- --rm170
elif [ "$#" -eq 1 ] && { [ "$1" = --rm170-wired-test ] || [ "$1" = --rm170-speech-test ]; }; then
	audio_test=wired
	if [ "$1" = --rm170-speech-test ]; then audio_test=speech; fi
	server=simba
	standalone=--standalone
	set -- --rm170
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-session-test ]; then
	audio_test=devsession
	server=simba
	standalone=--standalone
	set -- --rm170
elif [ "$#" -eq 1 ] && [ "$1" = --rm170-decoder-test ]; then
	audio_test=decoder
	standalone=--standalone
	set -- --rm170
elif [ "${1:-}" = --rm170-effects-test ] || [ "${1:-}" = --rm170-eq-test ] || [ "${1:-}" = --rm170-streams-test ] || [ "${1:-}" = --rm170-record-test ] || [ "${1:-}" = --rm170-tone-test ]; then
	[ "$#" -eq 2 ] || { echo "expected donor or simba" >&2; exit 1; }
	case "$2" in
		donor|simba) server=$2 ;;
		*) echo "expected donor or simba" >&2; exit 1 ;;
	esac
	case "$1" in
		--rm170-effects-test) audio_test=effects ;;
		--rm170-eq-test) audio_test=eqscope ;;
		--rm170-streams-test) audio_test=streams ;;
		--rm170-record-test) audio_test=devrecord ;;
		--rm170-tone-test) audio_test=devtone ;;
	esac
	standalone=--standalone
	set -- --rm170
fi
if [ "${1:-}" = --rm170-position-test ]; then
	[ "$#" -le 2 ] || { echo "expected at most one position test variant" >&2; exit 1; }
	audio_test=position
	standalone=--standalone
	rate=44100
	bitrate=128k
	position_mixer=--rm170
	position_test=position
	case "${2:-44100}" in
		original-player) position_mixer=--rm170-48k; position_test=position_player ;;
		simba-player) server=simba; position_test=position_player ;;
		44100) ;;
		48000) rate=48000 ;;
		64k) bitrate=64k ;;
		original) position_mixer=--rm170-48k ;;
		simba) server=simba ;;
		*) echo "expected 44100, 48000, 64k, original, simba, original-player or simba-player" >&2; exit 1 ;;
	esac
	set -- "$position_mixer"
fi
include=build/epoc32/include
if [ "$#" -eq 2 ] && [ "$1" = --rm170-native-test ] && [ "$2" = simba ]; then
	server=simba
	set -- --rm170-native-test
fi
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
	dsp="$VARIANT_DIR/dsp.mmp"
	isi="$VARIANT_DIR/isi.mmp"
	if [ "$audio_test" = speech ]; then isi="$VARIANT_DIR/isi_speech.mmp"; fi
	if [ "$audio_test" = devsession ]; then dsp="$VARIANT_DIR/dsp/test/stereo_driver.mmp"; fi
	python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$dsp" "$isi"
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
	if [ "$server" = simba ] || [ "$audio_test" = effects ] || [ "$audio_test" = eqscope ] || [ "$audio_test" = streams ] || [ "$audio_test" = devrecord ] || [ "$audio_test" = devtone ] || [ "$audio_test" = decoder ]; then native=; fi
	if [ -n "$standalone" ]; then
		python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/aamdaifdriver.mmp"
	fi
	if [ "$1" = --rm170-48k ]; then
		if [ "$audio_test" = position ]; then
			native=
		else
			native=--rm170-amr
		fi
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
	if [ "$1" = --rm170 ] && [ -z "$audio_test" ]; then
		startup=s60start
	fi
	sed -e "s|/e32strt.exe|/$startup.exe|" -e "s|$ROM/estart.txt|$OUT/estart.txt|" "$ROM/system.oby" > "$OUT/files.oby"
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/s60ekdata.mmp"
	cat "$ROM/rm170.oby" >> "$OUT/files.oby"
	if [ "$startup" = s60start ]; then
		fs=symbian/oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" -I "$fs/group" baseport/drivers/s60start/s60start.mmp
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" baseport/drivers/s60start/simstore.mmp baseport/drivers/s60start/slider.mmp
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/slider.exe \sys\bin\slider.exe' >> "$OUT/files.oby"
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/simstore.exe \sys\bin\simstore.exe' >> "$OUT/files.oby"
	fi
	if [ "$1" = --rm170-bt ]; then
		python3 tools/mmpbuild.py build -I "$VARIANT_DIR" baseport/drivers/bt/test/bttest.mmp
		printf '%s\n' 'file= build/epoc32/release/armv5/urel/bttest.exe \sys\bin\sysstart.exe' >> "$OUT/files.oby"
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
	echo "usage: tools/build-hybrid.sh [--rm133-midi | --rm133-smf | --rm170 | --rm170-donor | --rm170-48k | --rm170-native | --rm170-simba | --rm170-native-test [simba] | --rm170-session-test | --rm170-wired-test | --rm170-speech-test | --rm170-decoder-test | --rm170-effects-test donor|simba | --rm170-eq-test donor|simba | --rm170-streams-test donor|simba | --rm170-record-test donor|simba | --rm170-tone-test donor|simba | --rm170-position-test [44100|48000|64k|original|simba|original-player|simba-player] | --rm170-midi | --rm170-smf | --rm170-test | --rm170-bt | --rm170-power | --rm170-sd | --rm170-ecam]" >&2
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
if [ -n "$audio_test" ]; then
	case "$audio_test" in
		midi) test_mmp=mmf; test_exe=mmfmidi ;;
		smf) test_mmp=smf; test_exe=smfaudio ;;
		devrecord|devtone|speech|effects) test_mmp=$audio_test; test_exe=$audio_test ;;
		wired)
			test_mmp=wired
			test_exe=wired
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=700:sample_rate=44100:duration=3" -ac 2 -b:a 128k "$OUT/tone.mp3"
			printf '%s\n' "data= $OUT/tone.mp3 \resource\tone.mp3" >> "$OUT/files.oby"
			;;
		eqscope) test_mmp=eqscope; test_exe=eqscope ;;
		streams) test_mmp=streams; test_exe=streams ;;
		decoder)
			test_mmp=decoder
			test_exe=decoder
			for rate in 44100 48000; do
				ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=0.1*sin(2*PI*1000*t)|0.1*sin(2*PI*2000*t):s=$rate:d=0.2" \
					-b:a 128k -write_xing 0 -id3v2_version 0 "$OUT/decoder.mp3"
				name=KLow
				if [ "$rate" = 48000 ]; then name=KHigh; fi
				xxd -i -n "$name" "$OUT/decoder.mp3"
			done > "$include/mp3frames.inc"
			;;
		devsession)
			use_stereo_output
			sed -i "s|build/epoc32/release/armv5/urel/_sg2_dsp.dll|$OUT/urel/dspstereo.dll|" "$OUT/files.oby"
			test_mmp=devsession
			test_exe=devsession
			;;
		position)
			test_mmp=$position_test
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
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1000:sample_rate=44100:duration=6" \
				-ac 2 -b:a 128k -metadata title="Simba 44100" -id3v2_version 3 -write_id3v1 1 "$OUT/tone.mp3"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1600:sample_rate=48000:duration=0.21" "$OUT/alert.wav"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1200:sample_rate=8000:duration=0.21" "$OUT/voice.wav"
			printf 'MThd\000\000\000\006\000\000\000\001\000dMTrk\000\000\000\020\000\300\050\000\220Ed\206\100\200E\000\000\377/\000' > "$OUT/long.mid"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1800:sample_rate=48000:duration=2" -ac 2 -b:a 128k "$OUT/high.mp3"
			ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1400:sample_rate=44100:duration=1" -ac 2 -b:a 128k "$OUT/peer.mp3"
			bands="sin(2*PI*100*t)+sin(2*PI*450*t)+sin(2*PI*1100*t)+sin(2*PI*2500*t)+sin(2*PI*8000*t)"
			ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=0.05*($bands):s=44100:d=7" -ac 2 -b:a 128k "$OUT/presets.mp3"
			python3 tools/audio-no-rights.py "$OUT/peer.mp3"
			for file in tone.mp3 high.mp3 peer.mp3 voice.wav alert.wav long.mid presets.mp3 peer.dcf; do
				printf '%s\n' "data= $OUT/$file \resource\\$file" >> "$OUT/files.oby"
			done
			;;
	esac
	python3 tools/mmpbuild.py build $standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp/test/$test_mmp.mmp"
	printf '%s\n' 'file= build/epoc32/release/armv5/urel/'"$test_exe"'.exe \sys\bin\sysstart.exe' >> "$OUT/files.oby"
fi
if [ "$audio_test" = native ] || [ "$audio_test" = midi ] || [ "$audio_test" = smf ]; then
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
	sed -E -i "s@build/epoc32/release/armv5/urel/(_sg2_dsp.dll|_sg2_isi.dll|aamdaifdriver.ldd|btpower.ldd|ecam.dll|hci.dll|scdv.dll|baemmfmidicontroller.dll|wired.exe|speech.exe|devsession.exe|devrecord.exe|devtone.exe|decoder.exe|effects.exe|eqscope.exe|streams.exe|positionaudio.exe|nativeaudio.exe|mmfmidi.exe|smfaudio.exe)@$OUT/urel/\\1@g" "$OUT/ours.oby"
fi
build/hosttools/rombuild -logfile="$OUT/rombuild.log" "$OUT/ours.oby"
python3 tools/romlink.py "$DONOR/core.rom" "$OUT/ours.img" "$OUT/hybrid.img" --keep-both drtaeabi.dll \
	--keep-both scppnwdl.dll "$@" --share drtaeabi.dll "$COMPSUPP/drtaeabiu.def" "$COMPSUPP/drtaeabi_gcceu.def"
if [ "$server" = simba ]; then
	python3 tools/check-audio.py "$OUT" devimage
fi
flash="build/simba-$NAME-$IMAGE_NAME.bin"
if [ -n "$standalone" ] && [ -z "$production" ]; then
	flash="$OUT/test.bin"
	rm -f "$flash.esn"
fi
python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$OUT/hybrid.img" "$flash" \
	--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
echo "built $flash"
if [ "$audio_test" = speech ] || [ "$audio_test" = wired ] || [ "$audio_test" = native ] || [ "$audio_test" = devrecord ] || [ "$audio_test" = devtone ] || [ "$audio_test" = effects ] || [ "$audio_test" = eqscope ] || [ "$audio_test" = streams ] || [ "$audio_test" = devsession ] || [ "$audio_test" = decoder ]; then
	exec python3 tools/check-audio.py "$OUT" "$audio_test" "$server"
fi
if [ "$audio_test" = position ]; then
	if [ "$position_mixer" = --rm170-48k ]; then rate=48000; fi
	exec python3 tools/check-audio.py "$OUT" position "$rate"
fi
