"""Thumb calls and import literals in XIP code scanned for relocations."""
import struct
from argparse import Namespace

from romlink import IMG_CODE_ADDRESS, IMG_CODE_SIZE, ROM_BASE, Rom, donor_aliases, is_thumb_bl_within


def check_aliases():
	rom = Rom(struct.pack("<I", 0x10000079) + bytes(124), ROM_BASE)
	path = ("sys", "bin", "Player.dll")
	player = (path, 0, 128, ROM_BASE, 0)
	data = (("resource", "Player.dll"), 0, 4, ROM_BASE, 0)
	args = Namespace(rename_donor=[("PLAYER.dll", "Original.dll")], rename_prefix="simba_")
	assert donor_aliases(args, rom, [player, data], rom, [player], set(), set()) == {path: "Original.dll"}

	for alias, extra in (
		("SIMBA_scdv.dll", []),
		("Config.dat", [(("sys", "bin", "config.dat"), 0, 4, ROM_BASE, 0)]),
		("Original.dll", [(("other", "player.dll"), 0, 128, ROM_BASE, 0)]),
	):
		args.rename_donor = [("player.dll", alias)]
		try:
			donor_aliases(args, rom, [player] + extra, rom, [player], {"scdv.dll"}, set())
		except SystemExit:
			continue
		raise AssertionError(f"accepted ambiguous ROM entry {alias}")


def main():
	check_aliases()
	data = bytearray(0x128)
	struct.pack_into("<I", data, IMG_CODE_ADDRESS, ROM_BASE + 0x100)
	struct.pack_into("<I", data, IMG_CODE_SIZE, 0x20)
	rom = Rom(data, ROM_BASE)
	for offset, fixture, expected in (
		(0x100, "11 60 00 f0 0c e8 13 f8", True),  # str r1, [r2] / blx 0xf800011c / table
		(0x100, "11 60 00 f0 0c f8 13 f8", True),  # str r1, [r2] / bl 0xf800011e / table
		(0x100, "11 60 00 f0 0e e8 13 f8", False), # str r1, [r2] / blx 0xf8000120 (outside)
		(0x100, "04 f0 1f e5 00 f0 04 f8", False), # ldr pc, [pc, #-4] / import 0xf804f000
		(0x100, "00 00 00 00 ff f7 fc ff", True),  # bl 0xf8000100
		(0x120, "11 60 ff f7 f0 ff 13 f8", False), # initialised data beyond the code
	):
		data[offset:offset + 8] = bytes.fromhex(fixture)
		word = ROM_BASE + offset + 4
		assert is_thumb_bl_within(rom, ROM_BASE, word, rom.u32(word)) == expected, fixture
	print("PASS ROM aliases, XIP Thumb calls and import literals")


if __name__ == "__main__":
	main()
