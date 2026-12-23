"""Build a contiguous JTab handler from a Teakra PLOAD container."""
from pathlib import Path
import struct
import subprocess
import sys


PROGRAM_START = 0x1a59
PROGRAM_END = 0x1fc0
TRANSFER_WORDS = 0x400


def program(data):
	offset = 0
	words = []
	while offset + 4 <= len(data):
		kind, address = struct.unpack_from("<HH", data, offset)
		offset += 4
		if kind == 2:
			if not words or offset != len(data) or address != 0:
				raise ValueError("invalid module terminator")
			return start, words
		if kind != 0 or offset + 2 > len(data):
			raise ValueError("expected a PLOAD record")
		count, = struct.unpack_from("<H", data, offset)
		offset += 2
		if not count or offset + 2 * count > len(data):
			raise ValueError("invalid PLOAD extent")
		if address < PROGRAM_START or address + count > PROGRAM_END:
			raise ValueError("PLOAD outside the DSP 0801 module window")
		if len(words) + count > TRANSFER_WORDS:
			raise ValueError("module exceeds the DSP transfer buffer")
		if not words:
			start = address
		if address != start + len(words):
			raise ValueError("module segments must be contiguous")
		words.extend(struct.unpack_from(f"<{count}H", data, offset))
		offset += 2 * count
	raise ValueError("missing module terminator")


def assemble_modules(sources, directory):
	images = {}
	for source in sources:
		name = Path(source).stem
		if name in images:
			sys.exit(f"Duplicate DSP module name: {source}")
		start, words = assemble(source, directory)
		end = start + len(words)
		for other, (lower, upper) in images.items():
			if start < upper and lower < end:
				sys.exit(f"{source}: program memory overlaps {other}")
		images[name] = start, end


def assemble(source, directory):
	name = Path(source).stem
	binary = Path(directory) / (name + ".bin")
	try:
		text = subprocess.check_output(["arm-none-eabi-gcc", "-E", "-x", "assembler-with-cpp", source])
		subprocess.run(["teak-assembler", "--entry", "0", "-", binary], input=text, check=True)
		start, words = program(binary.read_bytes())
		lines = [f"const TUint16 KEntry = 0x{start:04x};", "static const TUint16 KProgram[] = {"]
		for i in range(0, len(words), 8):
			lines.append("\t" + ", ".join(f"0x{word:04x}" for word in words[i:i + 8]) + ",")
		lines.append("};")
		(Path(directory) / (name + ".inc")).write_text("\n".join(lines) + "\n")
		return start, words
	except (OSError, ValueError, subprocess.CalledProcessError) as error:
		sys.exit(f"{source}: {error}")
