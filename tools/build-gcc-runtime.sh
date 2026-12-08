#!/bin/sh
# Build the parts of the GCC 14.2 run-time libraries whose behaviour depends on the target OS for the Symbian
# ABI, with the arm-none-eabi-gcc that builds everything else. arm-none-symbianelf-gcc built libgcc and
# libsupc++ with __symbian__, under which the C++ exception tables hold typeinfo references
# (R_ARM_TARGET2) as absolute addresses, as RVCT does (libgcc/config/arm/unwind-arm.h); the libraries of
# arm-none-eabi read them as PC-relative. These objects come before those libraries in every link.
set -eu
cd "$(dirname "$0")/.."
VERSION=14.2.0
SHA256=a7b39bc69cbf9e25826c5a60ab26477001f7c08d85cec04bc0e29cabed6f3cc9
OUT="$PWD/build/gcc"
TARBALL="$OUT/gcc-$VERSION.tar.xz"
SRC="$OUT/gcc-$VERSION"
LIB="$PWD/build/gcc-runtime"

mkdir -p "$OUT" "$LIB/obj"
[ -f "$TARBALL" ] || curl -sfL -o "$TARBALL" "https://ftp.gnu.org/gnu/gcc/gcc-$VERSION/gcc-$VERSION.tar.xz"
echo "$SHA256  $TARBALL" | sha256sum -c --quiet
[ -d "$SRC/libgcc" ] || tar -C "$OUT" -xJf "$TARBALL" "gcc-$VERSION/libgcc" "gcc-$VERSION/libstdc++-v3/libsupc++" \
	"gcc-$VERSION/include" "gcc-$VERSION/gcc/tsystem.h"

# The options of tools/mmpbuild.py for ARM code, and the visibility libgcc gives its static objects
FLAGS="-march=armv5t -marm -mapcs -mthumb-interwork -mfloat-abi=soft -O2 -fshort-wchar -fno-short-enums -D__symbian__"
# unwind-arm.c needs no configuration of the GCC build, only the system headers that tsystem.h includes
: > "$LIB/obj/tconfig.h"
arm-none-eabi-gcc $FLAGS -fvisibility=hidden -I"$LIB/obj" -I"$SRC/gcc" -I"$SRC/libgcc" -I"$SRC/include" \
	-c "$SRC/libgcc/config/arm/unwind-arm.c" -o "$LIB/obj/unwind-arm.o"
for source in eh_personality eh_call; do
	arm-none-eabi-g++ $FLAGS -fexceptions -include "$PWD/toolchain/eh_symbian_prefix.h" \
		-I"$SRC/libstdc++-v3/libsupc++" -I"$SRC/libgcc" \
		-c "$SRC/libstdc++-v3/libsupc++/$source.cc" -o "$LIB/obj/$source.o"
done
rm -f "$LIB/libgcc_symbian.a" "$LIB/libsupc++_symbian.a"
arm-none-eabi-ar cr "$LIB/libgcc_symbian.a" "$LIB/obj/unwind-arm.o"
arm-none-eabi-ar cr "$LIB/libsupc++_symbian.a" "$LIB/obj/eh_personality.o" "$LIB/obj/eh_call.o"
echo "built $LIB/libgcc_symbian.a $LIB/libsupc++_symbian.a"
