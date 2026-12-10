#!/usr/bin/env python3
"""Write an EL71 fullflash: the Symbian ROM image after the bootcore of a phone's fullflash.

The phone's bootcore, BCORE and EELITE (the first 512 KB) and the rest of the base fullflash stay as they are; the
ROM area 0x80000..0x80000 + ROM_SIZE holds the ROM image, erased after it. A flash larger than the base fullflash
is erased above it.
"""
import argparse

ROM_OFFSET = 0x00080000


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("base", help="fullflash of the phone, 64 MB")
	parser.add_argument("rom")
	parser.add_argument("output")
	parser.add_argument("--flash-size", type=lambda value: int(value, 0), required=True)
	parser.add_argument("--rom-size", type=lambda value: int(value, 0), required=True)
	args = parser.parse_args()

	flash = bytearray(open(args.base, "rb").read())
	if len(flash) > args.flash_size:
		raise SystemExit(f"the base fullflash is {len(flash)} bytes, more than the {args.flash_size} byte flash")
	flash += b"\xff" * (args.flash_size - len(flash))
	rom = open(args.rom, "rb").read()
	if len(rom) > args.rom_size:
		raise SystemExit(f"the ROM is {len(rom)} bytes, more than the {args.rom_size} byte ROM area")
	flash[ROM_OFFSET:ROM_OFFSET + args.rom_size] = rom + b"\xff" * (args.rom_size - len(rom))
	open(args.output, "wb").write(flash)


if __name__ == "__main__":
	main()
