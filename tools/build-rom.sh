#!/bin/sh
# Build the ROM image with rombuild from baseport/pmb8876/rom/textshell.oby and write the EL71 fullflash.
set -eu
cd "$(dirname "$0")/.."
OUT="$PWD/build/rom"
mkdir -p "$OUT"
build/hosttools/rombuild -logfile="$OUT/rombuild.log" baseport/pmb8876/rom/textshell.oby
python3 tools/mkflash.py "$OUT/pmb8876.img" build/simba-el71.bin
echo "built build/simba-el71.bin"
