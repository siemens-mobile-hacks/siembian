#!/bin/sh
# Run after building bootstrap, kernel and user binaries for BOARD.
set -eu
cd "$(dirname "$0")/.."
. tools/board.sh
: "${SIMBA_BASE_FULLFLASH:?Set SIMBA_BASE_FULLFLASH to the v45 fullflash for BOARD}"
. tools/audio-build.sh
echo "$testdir"
if [ "${1:-}" = spatial ] && [ "$BOARD" != siemens-e71 ]; then
	echo "The spatial test uses the E71 v45 Audio Script" >&2
	exit 1
fi
case "${1:-}" in
	mmf|smf)
		donor=rm170
		if [ "$MEMORY" = 32m ]; then donor=rm133; fi
		target=$donor-midi
		if [ "$1" = smf ]; then target=$donor-smf; fi
		tools/build-hybrid.sh "--$target"
		exec python3 tools/check-audio.py "$testdir" "$1"
		;;
	bank|recovery) mmp="$VARIANT_DIR/dsp/test/$1.mmp"; exe=eshell ;;
	player) mmp="$VARIANT_DIR/dsp/test/player.mmp"; exe=midiplayer ;;
	shared) mmp="$VARIANT_DIR/dsp/test/shared.mmp"; exe=midishared ;;
	irq) mmp="$VARIANT_DIR/dsp/test/irq.mmp"; exe=audioirq ;;
	history|spatial|jtab|equalizer|drain|drain-short|rates|oscillators|pulses) mmp="$VARIANT_DIR/dsp/test/$1.mmp"; exe=eshell ;;
	script) mmp="$VARIANT_DIR/dsp/test/script.mmp"; exe=audioscript ;;
	tails|underrun|hotplug) exe=mdaif$1; mmp=baseport/drivers/s60mdaif/test/$1.mmp ;;
	startup|mixer) mmp=baseport/drivers/s60mdaif/test/startup.mmp; exe=mdaifstartup ;;
	mic) mmp=baseport/drivers/s60mdaif/test/mic.mmp; exe=mdaifmic ;;
	isi) mmp=baseport/drivers/isi/test/audio.mmp; exe=isiaudiotest ;;
	click) mmp=baseport/drivers/isi/test/click.mmp; exe=keyclick ;;
	*) echo "usage: tools/test-audio.sh bank|player|mmf|smf|irq|shared|recovery|history|spatial|jtab|equalizer|drain|drain-short|rates|oscillators|pulses|script|click|mixer|startup|mic|isi|tails|underrun|hotplug" >&2; exit 1 ;;
esac
rm -f "$testdir/control.bin" "$testdir/control.bin.esn" "$testdir/control.wav"
rom="$VARIANT_DIR/rom"
python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$mmp" > "$testdir/build.log" 2>&1 ||
	{ tail -30 "$testdir/build.log"; exit 1; }
release=build/epoc32/release/armv5/urel
player=$release/eshell.exe
if [ "$exe" != eshell ]; then player="$testdir/urel/$exe.exe"; fi
sed -e "s/^romsize=.*/romsize=$ROM_SIZE/" -e "s@$release/eshell.exe@$player@" \
	-e "s|^romname=.*|romname=$testdir/test.img|" "$rom/textshell.oby" > "$testdir/test.oby"
cat "$rom/system.oby" >> "$testdir/test.oby"
case "$1" in
	history|spatial|jtab|equalizer) dsp=dspeq ;;
	recovery) dsp=dsprecovery ;;
	irq) dsp=dspirq ;;
	*)
		dsp=_sg2_dsp
		python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp.mmp" >> "$testdir/build.log" 2>&1 ||
			{ tail -30 "$testdir/build.log"; exit 1; }
		;;
esac
sed -i "s|$release/_sg2_dsp.dll|$testdir/urel/$dsp.dll|" "$testdir/test.oby"
if [ "$1" = spatial ] || [ "$1" = jtab ] || [ "$1" = equalizer ] || [ "$1" = pulses ]; then
	use_stereo_output
fi
case "$1" in
	bank|drain|drain-short|rates|oscillators|pulses)
		extension=$1
		if [ "$1" = bank ]; then extension=midibank; fi
		sed -n "/_sg2_dsp.dll/{s|$release/_sg2_dsp|$testdir/urel/$extension|;s/dsp.dll$/$extension.dll/;p;}" "$rom/system.oby" >> "$testdir/test.oby"
		;;
	click|script|history|spatial|jtab|equalizer|recovery) ;;
	*)
		python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/isi.mmp" >> "$testdir/build.log" 2>&1 ||
			{ tail -30 "$testdir/build.log"; exit 1; }
		sed -n "s|$release/_sg2_isi.dll|$testdir/urel/_sg2_isi.dll|p" "$rom/hybrid.oby" >> "$testdir/test.oby"
		;;
esac
if [ "$1" = irq ]; then
	python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/dsp/test/irq_driver.mmp" >> "$testdir/build.log" 2>&1 ||
		{ tail -30 "$testdir/build.log"; exit 1; }
fi
if [ "$1" = mic ] || [ "$1" = irq ] || [ "$1" = shared ] || [ "$1" = mixer ] || [ "$1" = startup ] || [ "$1" = tails ] || [ "$1" = underrun ] || [ "$1" = hotplug ]; then
	python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "$VARIANT_DIR/aamdaifdriver.mmp" >> "$testdir/build.log" 2>&1 ||
		{ tail -30 "$testdir/build.log"; exit 1; }
	sed -n "s|$release/aamdaifdriver.ldd|$testdir/urel/aamdaifdriver.ldd|p" "$rom/rm170.oby" >> "$testdir/test.oby"
fi
images=test
if [ "$1" = shared ] || { [ "$BOARD" = siemens-e71 ] && { [ "$1" = mixer ] || [ "$1" = oscillators ]; }; }; then
	images="test control"
	python3 tools/mmpbuild.py build --standalone -I "$VARIANT_DIR" "${mmp%.mmp}-control.mmp" > "$testdir/control-build.log" 2>&1 ||
		{ tail -30 "$testdir/control-build.log"; exit 1; }
	sed -e 's/mdaifstartup.exe/mdaifstartup-control.exe/g' \
		-e 's/midishared.exe/midishared-control.exe/g' -e 's/oscillators.dll/oscillators-control.dll/g' "$testdir/test.oby" > "$testdir/control.oby"
fi
for image in $images; do
	build/hosttools/rombuild -logfile="$testdir/rombuild.log" "$testdir/$image.oby" > "$testdir/rom.log" 2>&1 ||
		{ tail -20 "$testdir/rom.log"; exit 1; }
	rm -f "$testdir/$image.bin.esn"
	python3 tools/mkflash.py "$SIMBA_BASE_FULLFLASH" "$testdir/test.img" "$testdir/$image.bin" \
		--flash-size "$FLASH_SIZE" --rom-size "$ROM_SIZE"
done
python3 tools/check-audio.py "$testdir" "$1"
