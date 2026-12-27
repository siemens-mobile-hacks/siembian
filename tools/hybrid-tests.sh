# Sourced by build-hybrid.sh: put the tests of tests/hl and their runner in the place of the S60 start.
python3 tools/mmpbuild.py build baseport/drivers/s60import/simba_*.mmp tests/hl/import/*.mmp
python3 tools/mmpbuild.py build -I "$VARIANT_DIR" tests/runner/testrunner.mmp tests/hl/*/t_*.mmp
python3 tools/test-media.py "$OUT"
python3 -c 'import sys, zlib; print("%08x" % zlib.crc32(open(sys.argv[1], "rb").read()))' "$DONOR/rofs.img" > "$OUT/rofs.crc"
: > "$OUT/tests.txt"
{
	echo 'file= build/epoc32/release/armv5/urel/testrunner.exe \sys\bin\sysstart.exe'
	for mmp in tests/hl/*/t_*.mmp; do
		name="$(basename "$mmp" .mmp)"
		echo "$name" >> "$OUT/tests.txt"
		# An executable that imports a DLL of the donor cannot run in place, so the loader copies it to RAM.
		echo "data= build/epoc32/release/armv5/urel/$name.exe \\sys\\bin\\$name.exe"
	done
	for file in tests.txt rofs.crc tone.mp3 tone.wav tone.mid; do
		echo "data= $OUT/$file \\tests\\$file"
	done
} >> "$OUT/files.oby"
