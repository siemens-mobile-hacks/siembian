#!/bin/sh
# Build the GNU linker for arm-none-symbianelf: the BPABI linker (ld emulation armsymbian, elf32-littlearm-symbian)
# that the GCCE toolchain of the release used. GNU binutils 2.36 is the last release with the Symbian target.
set -eu
cd "$(dirname "$0")/.."
VERSION=2.36.1
SHA256=e81d9edf373f193af428a0f256674aea62a9d74dfe93f65192d4eae030b0f3b0
OUT="$PWD/build/binutils"
PREFIX="$PWD/build/binutils-install"
TARBALL="$OUT/binutils-$VERSION.tar.xz"

mkdir -p "$OUT"
[ -f "$TARBALL" ] || curl -sfL -o "$TARBALL" "https://ftp.gnu.org/gnu/binutils/binutils-$VERSION.tar.xz"
echo "$SHA256  $TARBALL" | sha256sum -c --quiet
[ -d "$OUT/binutils-$VERSION" ] || tar -C "$OUT" -xJf "$TARBALL"

mkdir -p "$OUT/build"
cd "$OUT/build"
[ -f Makefile ] || "../binutils-$VERSION/configure" --target=arm-none-symbianelf --prefix="$PREFIX" \
	--enable-obsolete --disable-nls --disable-werror --disable-gdb --disable-gdbserver --disable-sim --disable-gprof > configure.log
make -j"$(nproc)" all-ld > make.log
make install-ld > install.log
echo "built $PREFIX/bin/arm-none-symbianelf-ld"
