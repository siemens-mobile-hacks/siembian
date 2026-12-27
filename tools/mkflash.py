#!/usr/bin/env python3
"""Write a fullflash: the Symbian ROM image after the bootcore of a phone's fullflash.

Keep the bootcore, the EEPROM and the names of the phone model and its vendor. The ROM replaces the start of the stock
file systems. Prepare their remaining blocks for the first Symbian format of C:.
"""
import argparse
from pathlib import Path

ROM_OFFSET = 0x00080000
IDENTITY_OFFSET = ROM_OFFSET + 0xfc70
IDENTITY_SIZE = 32
FLASH_SIZE = 0x4000000
DRIVE_END = 0x3F40000
BLOCK_SIZE = 0x40000
ELKA_HEADER_SIZE = 32
ELKA_HEADER_STATES = (0xfffffff0, 0xffffffc0)
STOCK_VOLUMES = (b"FFS_0\0\0\0", b"FFS_1\0\0\0", b"FFS_2\0\0\0")


def prepare_drive(flash: bytearray, start: int) -> None:
	if start % BLOCK_SIZE:
		raise SystemExit("C: must start on an erase block boundary")
	stock = []
	for block in range(start, DRIVE_END, BLOCK_SIZE):
		header = block + BLOCK_SIZE - ELKA_HEADER_SIZE
		name = flash[header:header + 8]
		if name == b"\xff" * 8 and flash.count(0xff, block, block + BLOCK_SIZE) == BLOCK_SIZE:
			continue
		state = int.from_bytes(flash[header + 12:header + 16], "little")
		if name not in STOCK_VOLUMES or state not in ELKA_HEADER_STATES:
			return
		stock.append(block)
	for block in stock:
		flash[block:block + BLOCK_SIZE] = b"\xff" * BLOCK_SIZE


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("base", help="fullflash of the phone, 64 MB")
	parser.add_argument("rom")
	parser.add_argument("output")
	parser.add_argument("--rom-size", type=lambda value: int(value, 0), required=True)
	args = parser.parse_args()

	output = Path(args.output)
	if output.exists() and output.samefile(args.base):
		raise SystemExit("output must be separate from the base fullflash")
	if ROM_OFFSET + args.rom_size > DRIVE_END:
		raise SystemExit("ROM area overlaps EEPROM")
	flash = bytearray(Path(args.base).read_bytes())
	if len(flash) != FLASH_SIZE:
		raise SystemExit(f"the base fullflash is {len(flash)} bytes instead of {FLASH_SIZE}")
	rom = Path(args.rom).read_bytes()
	if len(rom) > args.rom_size:
		raise SystemExit(f"the ROM is {len(rom)} bytes, more than the {args.rom_size} byte ROM area")
	identity = flash[IDENTITY_OFFSET:IDENTITY_OFFSET + IDENTITY_SIZE]
	flash[ROM_OFFSET:ROM_OFFSET + args.rom_size] = rom + b"\xff" * (args.rom_size - len(rom))
	flash[IDENTITY_OFFSET:IDENTITY_OFFSET + IDENTITY_SIZE] = identity
	prepare_drive(flash, ROM_OFFSET + args.rom_size)
	output.write_bytes(flash)
	print(f"ROM: {len(rom)} of {args.rom_size} bytes used, {args.rom_size - len(rom)} bytes free")


if __name__ == "__main__":
	main()
