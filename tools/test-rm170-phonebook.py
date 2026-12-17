"""Check the first NOKIATSY phonebook request in a linked RM-170 hybrid ROM."""
import argparse
from pathlib import Path
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import (
	UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
	UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_SP,
)

DISPATCH = 0xF81C8CC0
WRITE = 0xF81C8768
DELETE = 0xF81C89EA
STACK = 0x100000
HANDLER = 0x100100
REQUEST = 0x100400
LOCATION = 0x100500
CONTACT = 0x100600


def check(code, ipc, book, transaction, location, expected):
	cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
	cpu.mem_map(0xF81C8000, 0x1000)
	cpu.mem_write(0xF81C8000, code)
	cpu.mem_map(STACK, 0x1000)
	cpu.mem_write(STACK + 8, struct.pack("<III", transaction, 0, HANDLER))
	cpu.mem_write(REQUEST + 4, struct.pack("<II", LOCATION, LOCATION + 4))
	cpu.mem_write(LOCATION, struct.pack("<iI", location, CONTACT))
	cpu.reg_write(UC_ARM_REG_SP, STACK)
	cpu.reg_write(UC_ARM_REG_R5, REQUEST)
	cpu.reg_write(UC_ARM_REG_R6, ipc)
	cpu.reg_write(UC_ARM_REG_R7, book)
	cpu.emu_start(DISPATCH | 1, expected, count=48)
	assert cpu.reg_read(UC_ARM_REG_PC) == expected, (ipc, book, location)
	assert cpu.reg_read(UC_ARM_REG_R0) == HANDLER
	assert cpu.reg_read(UC_ARM_REG_R1) == transaction
	assert cpu.reg_read(UC_ARM_REG_R2) == book
	assert cpu.reg_read(UC_ARM_REG_R3) == (location & 0xFFFFFFFF)
	if expected == WRITE:
		assert cpu.mem_read(STACK, 4) == struct.pack("<I", CONTACT)
		assert cpu.mem_read(HANDLER + 292, 4) == struct.pack("<I", 1)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("rom", type=Path)
	args = parser.parse_args()
	with args.rom.open("rb") as rom:
		rom.seek(0x1C8000)
		code = rom.read(4096)
	for book, transaction in ((7, 1), (9, 2)):
		for location in (2, 0, -1):
			check(code, 1000602, book, transaction, location, WRITE)
		check(code, 1000606, book, transaction, 2, DELETE)
	print("RM-170 ADN and FDN replacement, creation and deletion passed")


if __name__ == "__main__":
	main()
