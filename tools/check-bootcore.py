"""Check the Siemens bootcore ABI in an SG2 fullflash or EL71 firmware slice."""
import argparse
from pathlib import Path
import struct


FLASH_SIZE = 0x4000000
FIRMWARE_OFFSET = 0x80000
EL71_SLICE_SIZE = 0x3f40000 - FIRMWARE_OFFSET
IDENTITIES = [struct.pack("16s16s", *names) for names in ((b"EL71", b"SIEMENS"), (b"E71", b"BENQ-SIEMENS"))]


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("flash", type=Path)
	args = parser.parse_args()
	with args.flash.open("rb") as flash:
		size = args.flash.stat().st_size
		if size == FLASH_SIZE:
			flash.seek(FIRMWARE_OFFSET)
			size -= FIRMWARE_OFFSET
		elif size != EL71_SLICE_SIZE:
			raise SystemExit("Expected an SG2 fullflash or an EL71 slice starting at 0xA0080000")
		rom = flash.read(0x10000)

	if rom[0x3c:0x40] != b"CJKT" or struct.unpack_from("<I", rom, 0x38)[0] != 0xa0080200:
		raise SystemExit("Unexpected SG2 boot entry")
	if rom[0xfc50] != 0:
		raise SystemExit("Expected firmware version 00")
	if rom[0xfc70:0xfc90] not in IDENTITIES:
		raise SystemExit("Expected the firmware identity of an EL71 or E71")
	if rom[0xfd00:0xfe00] != b"\xff" * 256:
		raise SystemExit("Expected erased firmware pointers")
	if rom[0xfe00:0xfe04] != bytes.fromhex("00 02 4c 53"):
		raise SystemExit("Missing SG2 v2.0 service table. Bootcore cannot use the firmware BKEY service.")
	target = struct.unpack_from("<I", rom, 0xfe04)[0] - 0xa0080000
	if target % 4 or not 0x200 <= target < 0xfc00:
		raise SystemExit("Invalid bootcore read service address")
	if rom[target:target + 4] in (bytes(4), b"\xff" * 4):
		raise SystemExit("Empty bootcore read service target")
	if rom[0xfe08:] != b"\xff" * 504:
		raise SystemExit("Unexpected SG2 service entries or padding")
	base, length, root = struct.unpack_from("<III", rom, 0x8c)
	if length > size or not 0x10000 <= root - base <= length - 12:
		raise SystemExit("Invalid ROM directory placement")
	print("PASS SG2 ROM layout only")
	print("WARNING: Reflashing through BSL has not been verified.")


if __name__ == "__main__":
	main()
