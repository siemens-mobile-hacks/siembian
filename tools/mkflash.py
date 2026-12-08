#!/usr/bin/env python3
"""Write an EL71 fullflash: the Symbian ROM image at the start of the 64 MB NOR flash, the rest erased."""
import argparse

FLASH_SIZE = 64 * 1024 * 1024


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("rom")
	parser.add_argument("output")
	args = parser.parse_args()

	rom = open(args.rom, "rb").read()
	if len(rom) > FLASH_SIZE:
		raise SystemExit(f"the ROM is {len(rom)} bytes, more than the flash")
	open(args.output, "wb").write(rom + b"\xff" * (FLASH_SIZE - len(rom)))


if __name__ == "__main__":
	main()
