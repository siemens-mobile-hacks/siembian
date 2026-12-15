"""Check the RM-170 v07.36 SIP push thread startup in a linked hybrid image."""
import struct
import sys
from pathlib import Path

from romlink import ROM_BASE, Rom, exports


RENDEZVOUS = 1783
RESUME = 1795
WAIT = 604


def main():
	rom = Rom(Path(sys.argv[1]).read_bytes(), ROM_BASE)
	images = {path[-1].lower(): addr for path, _, _, addr, _ in rom.files()}
	euser = exports(rom, images["euser.dll"])
	start = 0xF930F1F6
	offset = start - ROM_BASE
	code = struct.unpack_from("<9H", rom.data, offset)
	# add r1, sp, #12 / add r0, sp, #284 / str r6, [sp, #16]
	if code[:3] != (0xA903, 0xA847, 0x9604) or code[5] != 0xA847 or code[8] != 0xA803:
		raise SystemExit("Incorrect SIP push thread or rendezvous status argument")
	for i, ordinal in ((3, RENDEZVOUS), (6, RESUME), (9, WAIT)):
		pc = (start + 2 * i + 4) & ~3
		first, second = struct.unpack_from("<HH", rom.data, offset + 2 * i)
		if first != 0xF000 or (second & 0xF801) != 0xE800:
			raise SystemExit(f"Expected Thumb BLX to EUSER ordinal {ordinal} at {start + 2 * i:#x}")
		veneer = pc + 2 * (second & 0x7FF)
		if rom.u32(veneer) != 0xE51FF004 or rom.u32(veneer + 4) != euser[ordinal - 1]:
			raise SystemExit(f"Incorrect import veneer at {veneer:#x} for EUSER ordinal {ordinal}")
	print("PASS RM-170 SIP push rendezvous before resume and wait")


if __name__ == "__main__":
	main()
