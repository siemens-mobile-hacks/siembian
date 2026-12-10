#!/usr/bin/env python3
"""Write an EL71 fullflash: the Symbian ROM image in the firmware area of a phone's fullflash.

The phone's bootcore, BCORE and EELITE (the first 512 KB), the drive C: area and the EEFULL and EXIT blocks
stay as they are in the base fullflash; the firmware area 0x80000..0x2000000 holds the ROM image, erased after it.
"""
import argparse

FLASH_SIZE = 64 * 1024 * 1024
ROM_OFFSET = 0x00080000
ROM_END = 0x02000000


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("base", help="fullflash of the phone, 64 MB")
	parser.add_argument("rom")
	parser.add_argument("output")
	args = parser.parse_args()

	flash = bytearray(open(args.base, "rb").read())
	if len(flash) != FLASH_SIZE:
		raise SystemExit(f"the base fullflash is {len(flash)} bytes, not {FLASH_SIZE}")
	rom = open(args.rom, "rb").read()
	if len(rom) > ROM_END - ROM_OFFSET:
		raise SystemExit(f"the ROM is {len(rom)} bytes, more than the firmware area")
	flash[ROM_OFFSET:ROM_END] = rom + b"\xff" * (ROM_END - ROM_OFFSET - len(rom))
	open(args.output, "wb").write(flash)


if __name__ == "__main__":
	main()
