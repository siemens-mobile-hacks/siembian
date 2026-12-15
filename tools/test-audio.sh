#!/bin/sh
# Run after building bootstrap, kernel and user binaries for BOARD.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
: "${SIMBA_BASE_FULLFLASH:?Set SIMBA_BASE_FULLFLASH to the v45 fullflash for BOARD}"
case "${1:-}" in
	mmf|smf)
		donor=rm170
		if [ "$MEMORY" = 32m ]; then donor=rm133; fi
		target=$donor-midi
		if [ "$1" = smf ]; then target=$donor-smf; fi
		tools/build-hybrid.sh "--$target"
		testdir=$(mktemp -d build/audio-"$BOARD"-"$1".XXXXXX)
		echo "$testdir"
		cp "build/simba-hybrid-$target-$IMAGE_NAME.bin" "$testdir/test.bin"
		exec python3 tools/check-audio.py "$testdir" "$1"
		;;
	bank|recovery) mmp="$VARIANT_DIR/dsp/test/$1.mmp"; exe=eshell ;;
	player) mmp="$VARIANT_DIR/dsp/test/player.mmp"; exe=midiplayer ;;
	shared) mmp="$VARIANT_DIR/dsp/test/shared.mmp"; exe=midishared ;;
	irq) mmp="$VARIANT_DIR/dsp/test/irq.mmp"; exe=audioirq ;;
	equalizer|drain|drain-short|rates|oscillators|pulses) mmp="$VARIANT_DIR/dsp/test/$1.mmp"; exe=eshell ;;
	script) mmp="$VARIANT_DIR/dsp/test/script.mmp"; exe=audioscript ;;
	tails|underrun) exe=mdaif$1; mmp=baseport/drivers/s60mdaif/test/$1.mmp ;;
	startup|mixer) mmp=baseport/drivers/s60mdaif/test/startup.mmp; exe=mdaifstartup ;;
	isi) mmp=baseport/drivers/isi/test/audio.mmp; exe=isiaudiotest ;;
	click) mmp=baseport/drivers/isi/test/click.mmp; exe=keyclick ;;
	*) echo "usage: tools/test-audio.sh bank|player|mmf|smf|irq|shared|recovery|equalizer|drain|drain-short|rates|oscillators|pulses|script|click|mixer|startup|isi|tails|underrun" >&2; exit 1 ;;
esac
testdir=$(mktemp -d build/audio-"$BOARD"-"$1".XXXXXX)
echo "$testdir"
rom="$VARIANT_DIR/rom"
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$mmp" > "$testdir/build.log" 2>&1 ||
	{ tail -30 "$testdir/build.log"; exit 1; }
sed -e "s/^romsize=.*/romsize=$ROM_SIZE/" -e "s@/eshell.exe@/$exe.exe@" \
	-e "s|^romname=.*|romname=$testdir/test.img|" "$rom/textshell.oby" > "$testdir/test.oby"
cat "$rom/system.oby" >> "$testdir/test.oby"
if [ "$1" = equalizer ] || [ "$1" = pulses ]; then
	board=${SIMBA_BOARD_CONFIG:-$HOME/dev/sie/pmb887x-emu/bsp/lib/data/board/$BOARD.toml}
	cat > "$testdir/stereo.toml" <<EOF
[board]
extends = "$(realpath --relative-to="$testdir" "$board")"
[peripheral.LOUDSPEAKER]
port = { in = "PMIC:STEREO" }
EOF
	export SIMBA_BOARD_CONFIG="$PWD/$testdir/stereo.toml"
fi
if [ "$1" = equalizer ]; then
	sed -i 's/_sg2_dsp.dll/dspeq.dll/g' "$testdir/test.oby"
elif [ "$1" = recovery ]; then
	sed -i 's/_sg2_dsp.dll/dsprecovery.dll/g' "$testdir/test.oby"
elif [ "$1" = bank ] || [ "$1" = drain ] || [ "$1" = drain-short ] || [ "$1" = rates ] || [ "$1" = oscillators ] || [ "$1" = pulses ]; then
	extension=$1
	if [ "$1" = bank ]; then extension=midibank; fi
	sed -n "/_sg2_dsp.dll/{s/_sg2_dsp/$extension/g;s/dsp.dll/$extension.dll/g;p;}" "$rom/system.oby" >> "$testdir/test.oby"
elif [ "$1" != click ] && [ "$1" != script ]; then
	grep "_sg2_isi.dll" "$rom/hybrid.oby" >> "$testdir/test.oby"
fi
if [ "$1" = irq ]; then
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "$VARIANT_DIR/dsp/test/irq_driver.mmp" >> "$testdir/build.log" 2>&1 ||
		{ tail -30 "$testdir/build.log"; exit 1; }
	sed -i 's/_sg2_dsp.dll/dspirq.dll/g' "$testdir/test.oby"
fi
if [ "$1" = irq ] || [ "$1" = shared ] || [ "$1" = mixer ] || [ "$1" = startup ] || [ "$1" = tails ] || [ "$1" = underrun ]; then
	grep aamdaifdriver.ldd "$rom/rm170.oby" >> "$testdir/test.oby"
fi
control=
if [ "$1" = shared ] || { [ "$BOARD" = siemens-e71 ] && { [ "$1" = mixer ] || [ "$1" = oscillators ]; }; }; then
	control="$testdir/control"
	mkdir "$control"
	python3 tools/mmpbuild.py build -I "$VARIANT_DIR" "${mmp%.mmp}-control.mmp" > "$control/build.log" 2>&1 ||
		{ tail -30 "$control/build.log"; exit 1; }
	sed -e "s|^romname=.*|romname=$control/test.img|" -e 's/mdaifstartup.exe/mdaifstartup-control.exe/g' \
		-e 's/midishared.exe/midishared-control.exe/g' -e 's/oscillators.dll/oscillators-control.dll/g' "$testdir/test.oby" > "$control/test.oby"
fi
for dir in "$testdir" ${control:+"$control"}; do
	build/hosttools/rombuild -logfile="$dir/rombuild.log" "$dir/test.oby" > "$dir/rom.log" 2>&1 ||
		{ tail -20 "$dir/rom.log"; exit 1; }
	python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$dir/test.img" "$dir/test.bin" \
		--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
done
python3 tools/check-audio.py "$testdir" "$1"
