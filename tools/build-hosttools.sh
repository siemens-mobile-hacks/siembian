#!/bin/sh
# Build the Symbian host tools rombuild, elf2e32, rcomp and uidcrc from oss.FCL.sftools.dev.build with the host g++.
# The flags follow the Raptor TOOLS2 Linux configuration (sbsv2/raptor/lib/config/gcc.xml): a 32-bit build
# with the mingw prefix header, which toolchain/host_prefix.h extends for the modern libstdc++.
set -eu
cd "$(dirname "$0")/.."
TOOLS="$PWD/symbian/oss.FCL.sftools.dev.build"
KERNEL="$PWD/symbian/oss.FCL.sf.os.kernelhwsrv"
IMG="$TOOLS/imgtools"
BOOST_THREAD="$PWD/third_party/boost-thread"
BOOST_REGEX="$PWD/third_party/boost-regex"
OUT="${OUT:-$PWD/build/hosttools}"

CXXFLAGS="-m32 -O2 -w -fpermissive
	-I$TOOLS/cpptoolsplat/mingw-gcc-3.4.5 -include $PWD/toolchain/host_prefix.h
	-D_GLIBCXX__PTHREADS -D_GLIBCXX_USE_CXX11_ABI=0
	-D__SYMBIAN32__ -D__TOOLS__ -D__TOOLS2__ -D__EXE__ -D__SUPPORT_CPP_EXCEPTIONS__ -D__LINUX__ -D__TOOLS2_LINUX__
	-I$IMG/imglib/boostlibrary -I$IMG/imglib/inc -I$IMG/imglib/compress
	-I$KERNEL/kernel/eka/include -I$KERNEL/userlibandfileserver/fileserver/inc"

# compile <object directory> <extra flags> <source...>: compiles every source and prints the objects
compile() {
	objdir="$1"
	flags="$2"
	shift 2
	mkdir -p "$objdir"
	failed=0
	for src in "$@"; do
		obj="$objdir/$(basename "$src").o"
		# shellcheck disable=SC2086
		if g++ $CXXFLAGS $flags -c "$src" -o "$obj" 2> "$obj.err"; then
			echo "$obj"
		else
			failed=$((failed + 1))
			echo "FAIL $src: $(grep -m1 'error' "$obj.err")" >&2
		fi
	done
	[ "$failed" -eq 0 ]
}

# Boost.Thread and Boost.Regex 1.39, the version of the boost headers in imglib/boostlibrary
boost_objects="$(compile "$OUT/obj/boost" "-std=gnu++98 -DBOOST_THREAD_BUILD_LIB" \
	"$BOOST_THREAD/src/pthread/exceptions.cpp" "$BOOST_THREAD/src/pthread/once.cpp" \
	"$BOOST_THREAD/src/pthread/thread.cpp" \
	"$BOOST_REGEX/src/cpp_regex_traits.cpp" "$BOOST_REGEX/src/instances.cpp" "$BOOST_REGEX/src/regex.cpp" \
	"$BOOST_REGEX/src/regex_raw_buffer.cpp" "$BOOST_REGEX/src/regex_traits_defaults.cpp" \
	"$BOOST_REGEX/src/static_mutex.cpp")"

# rombuild: the sources of romtools/rombuild/rombuild.mmp
rombuild_objects="$(compile "$OUT/obj/rombuild" \
	"-std=gnu++98 -I$IMG/imglib/symbolutil -I$IMG/imglib/patchdataprocessor/include
	-I$IMG/imglib/parameterfileprocessor/include -I$IMG/imglib/uniconv/include -I$IMG/imglib/memmap/include
	-I$IMG/imglib/e32image/deflate" \
	"$IMG"/romtools/rombuild/r_dir.cpp "$IMG"/romtools/rombuild/r_header.cpp "$IMG"/romtools/rombuild/r_obey.cpp \
	"$IMG"/romtools/rombuild/r_srec.cpp "$IMG"/romtools/rombuild/r_rom.cpp "$IMG"/romtools/rombuild/rombuild.cpp \
	"$IMG"/romtools/rombuild/r_build.cpp "$IMG"/romtools/rombuild/r_collapse.cpp \
	"$IMG"/romtools/rombuild/r_global.cpp "$IMG"/romtools/rombuild/r_areaset.cpp \
	"$IMG"/romtools/rombuild/r_coreimage.cpp "$IMG"/romtools/rombuild/r_coreimagereader.cpp \
	"$IMG"/imglib/symbolutil/symbolgenerator.cpp "$IMG"/imglib/symbolutil/symbolprocessunit.cpp \
	"$IMG"/imglib/symbolutil/bsymutil.cpp "$IMG"/imglib/symbolutil/loggingexception.cpp \
	"$IMG"/imglib/symbolutil/logparser.cpp \
	"$IMG"/imglib/e32uid/e32uid.cpp \
	"$IMG"/imglib/host/h_file.cpp "$IMG"/imglib/host/h_mem.cpp "$IMG"/imglib/host/h_utl.cpp \
	"$IMG"/imglib/host/utf16string.cpp \
	"$IMG"/imglib/e32image/e32image.cpp \
	"$IMG"/imglib/e32image/deflate/decode.cpp "$IMG"/imglib/e32image/deflate/encode.cpp \
	"$IMG"/imglib/e32image/deflate/deflate.cpp "$IMG"/imglib/e32image/deflate/inflate.cpp \
	"$IMG"/imglib/e32image/deflate/panic.cpp "$IMG"/imglib/e32image/deflate/compress.cpp \
	"$IMG"/imglib/compress/byte_pair.cpp "$IMG"/imglib/compress/pagedcompress.cpp \
	"$IMG"/imglib/memmap/source/memmap.cpp "$IMG"/imglib/memmap/source/memmaputils.cpp \
	"$IMG"/imglib/patchdataprocessor/source/patchdataprocessor.cpp \
	"$IMG"/imglib/parameterfileprocessor/source/parameterfileprocessor.cpp \
	"$IMG"/imglib/uniconv/source/uniconv.cpp)"
# shellcheck disable=SC2086
g++ -m32 -o "$OUT/rombuild" $rombuild_objects $boost_objects -lpthread
echo "built $OUT/rombuild"

# elf2e32: the sources of e32tools/elf2e32/group/elf2e32.mmp; it uses the pre-standard std::hash_map
ELF2E32="$TOOLS/e32tools/elf2e32"
elf2e32_objects="$(compile "$OUT/obj/elf2e32" \
	"-std=gnu++11 -include $PWD/toolchain/elf2e32_prefix.h -I$ELF2E32/source -I$ELF2E32/include
	-I$TOOLS/bintools/elftools/inc" \
	"$ELF2E32"/source/*.cpp "$IMG"/imglib/host/h_utl.cpp \
	"$IMG"/imglib/compress/byte_pair.cpp "$IMG"/imglib/compress/pagedcompress.cpp)"
# shellcheck disable=SC2086
g++ -m32 -o "$OUT/elf2e32" $elf2e32_objects
echo "built $OUT/elf2e32"

# rcomp: the sources of bintools/rcomp/group/rcomp.mmp
RCOMP="$TOOLS/bintools/rcomp"
rcomp_objects="$(compile "$OUT/obj/rcomp" "-std=gnu++98 -I$RCOMP/inc -I$RCOMP/src" \
	"$RCOMP"/src/*.cpp $(ls "$RCOMP"/src/*.CPP | grep -v LINKARRA))"
# shellcheck disable=SC2086
g++ -m32 -o "$OUT/rcomp" $rcomp_objects
echo "built $OUT/rcomp"

# uidcrc: the sources of imgtools/imglib/group/uidcrc.mmp; rcomp runs it
uidcrc_objects="$(compile "$OUT/obj/uidcrc" "-std=gnu++98" "$IMG"/imglib/e32uid/uidcrc.cpp "$IMG"/imglib/e32uid/e32uid.cpp)"
# shellcheck disable=SC2086
g++ -m32 -o "$OUT/uidcrc" $uidcrc_objects
echo "built $OUT/uidcrc"
