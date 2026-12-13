# Extract TI BRF6150 v007 command packets from the Siemens fullflash for the H4 transport.
import argparse
from pathlib import Path
import struct
import zlib


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("output", type=Path)
	args = parser.parse_args()
	data = args.fullflash.read_bytes()
	offset = 0
	while True:
		offset = data.find(b"BTSB\x01\0\0\0", offset)
		if offset < 0:
			parser.error("BRF6150 BTSB v007 not found")
		script = data[offset:offset + 0x2d35]
		if len(script) == 0x2d35 and zlib.crc32(script) == 0xa8c7224a:
			break
		offset += 4
	cursor = 32
	commands = bytearray()
	while cursor < len(script):
		action, size = struct.unpack_from("<HH", script, cursor)
		cursor += 4
		if action == 1:
			packet = script[cursor:cursor + size]
			if len(packet) != size or size < 4 or packet[0] != 1 or packet[3] != size - 4:
				parser.error("Bad H4 command in BTSB")
			commands.extend(packet)
		cursor += size
	# The EL71 script switches to HCILL. Simba uses plain H4 on the wire.
	if not commands.endswith(bytes.fromhex("010cff020101")):
		parser.error("Missing EL71 SET_SLEEP_MODE")
	del commands[-6:]
	with args.output.open("w") as out:
		for i in range(0, len(commands), 16):
			print(", ".join(f"0x{value:02x}" for value in commands[i:i + 16]) + ",", file=out)


if __name__ == "__main__":
	main()
