#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
object="${1:-build/obj/_sg2_kapmb8876.dll/clock.cpp.o}"
code=$(arm-none-eabi-objdump -drC -j .text.clock "$object")
printf '%s\n' "$code" | awk '
/<SwitchCpuClock\(.*\)>:$/ { start = 1 }
/<WriteClockRegister\(.*\)>:$/ { writer = start }
/<Pmb8876ClockInit\(\)>:$/ { end = writer; exit }
start && /R_ARM_|[[:space:]](push|pop|bl|blx)[[:space:]]|[[:space:]]sp[, \]]/ {
	print "External reference, call or stack access in SRAM clock code:", $0
	failed = 1
}
END {
	if (!end || failed)
		exit 1
	print "PASS self-contained SRAM clock code"
}'
