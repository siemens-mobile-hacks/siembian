#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
OUT="$out" tools/build-bootstrap.sh
arm-none-eabi-as -mcpu=arm926ej-s -o "$out/start.o" - <<ASM
.global _start
_start:
	bl run_tests
	mov r7, #1
	svc #0
.section .sram,"aw",%nobits
.space 0x1000
.section .eelite,"aw",%nobits
.space 0x40000
.section .rom,"ax"
.incbin "$out/bootstrap.bin"
ASM
arm-none-eabi-g++ -mcpu=arm926ej-s -marm -O2 -Wall -Wextra -Werror -ffreestanding -fno-exceptions -nostdlib \
	-Wl,-Ttext=0x10000,--section-start=.sram=0x80000,--section-start=.eelite=0xA0040000,--section-start=.rom=0xA0080000 \
	"$out/start.o" tools/test-bootcore-arm.cpp -o "$out/test"
qemu-arm -cpu arm926 "$out/test"
echo "PASS bootcore read service"
