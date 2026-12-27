#!/usr/bin/env python3
"""Write a fullflash: the Symbian ROM image after the bootcore of a phone's fullflash.

Keep the bootcore, the EEPROM and the names of the phone model and its vendor. The ROM replaces the start of the stock
file systems. Symbian formats C: over the rest of them at its first start.
"""
import argparse
from pathlib import Path

ROM_OFFSET = 0x00080000
IDENTITY_OFFSET = ROM_OFFSET + 0xfc70
IDENTITY_SIZE = 32
FLASH_SIZE = 0x4000000
SCAN_STEP = 0x10000
LARGE_PARTITION_SIZE = 0x40000
HEADER_SIZE = 16
TRAILER_SIZE = 32
EEPROM_NAMES = (b"EELITE\0\0", b"EEFULL\0\0")


def partitions(flash: bytes) -> list[int]:
	"""Find EELITE and EEFULL: 256 KiB with the header at the end, or 128 KiB with the header at the start."""
	found = []
	for step in range(0, len(flash), SCAN_STEP):
		if is_eeprom_header(flash[step:step + HEADER_SIZE]):
			found.append(step)
		end = step + SCAN_STEP
		if is_eeprom_header(flash[end - TRAILER_SIZE:end]):
			found.append(end - LARGE_PARTITION_SIZE)
	return found


def is_eeprom_header(header: bytes) -> bool:
	return header[:8] in EEPROM_NAMES and header[10:].rstrip(b"\xff") == b"\0\0\xf0"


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
	flash = bytearray(Path(args.base).read_bytes())
	if len(flash) != FLASH_SIZE:
		raise SystemExit(f"the base fullflash is {len(flash)} bytes instead of {FLASH_SIZE}")
	eeprom = sorted(start for start in partitions(flash) if start >= ROM_OFFSET)
	if not eeprom:
		raise SystemExit("the base fullflash has no EEFULL after the bootcore")
	if ROM_OFFSET + args.rom_size > eeprom[0]:
		raise SystemExit(f"the ROM area overlaps the EEPROM at {eeprom[0]:#x}")
	rom = Path(args.rom).read_bytes()
	if len(rom) > args.rom_size:
		raise SystemExit(f"the ROM is {len(rom)} bytes, more than the {args.rom_size} byte ROM area")
	identity = flash[IDENTITY_OFFSET:IDENTITY_OFFSET + IDENTITY_SIZE]
	flash[ROM_OFFSET:ROM_OFFSET + args.rom_size] = rom + b"\xff" * (args.rom_size - len(rom))
	flash[IDENTITY_OFFSET:IDENTITY_OFFSET + IDENTITY_SIZE] = identity
	output.write_bytes(flash)
	print(f"ROM: {len(rom)} of {args.rom_size} bytes used, {args.rom_size - len(rom)} bytes free")


if __name__ == "__main__":
	main()
