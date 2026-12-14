"""Extract the v45 Siemens MIDI instrument map and DSP bank from a phone fullflash."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct

INSTRUMENTS = "d9bf3ae65d98b6590d0494b84ede6a6cf07961253aef5dd3404bacaec15f1ff5"
BANK = "a6c9fcffec735e59599a086ddbbdb182a9c55f5381ce2252ee9a904abed16c33"
SYNTH = "d402e5142bb861c33ef2bcf76dbda8b9c5165bb73ac2cf18fdd4f1d611d7528e"
MAP_WORDS = 0x900
TABLE_WORDS = MAP_WORDS + 299 * 7
BANK_WORDS = 0x155d
PITCH = struct.Struct("<13I")
BEND = struct.Struct("<1001H")
DRUMS_OFFSET = PITCH.size + BEND.size
VELOCITY_OFFSET = DRUMS_OFFSET + 47
SYNTH_SIZE = VELOCITY_OFFSET + 127


def extract(flash):
	if len(flash) != 64 * 1024 * 1024:
		raise ValueError("expected a 64 MiB base fullflash")
	if flash.startswith(b"45\0SIEMENS\0EL71\0", 0x81081):
		start, pitch = 0x86ba64, 0x889cd8
	elif flash.startswith(b"45\0BENQ-SIEMENS\0E71\0", 0x81081):
		start, pitch = 0x86166c, 0x880328
	else:
		raise ValueError("expected Siemens EL71 or BenQ-Siemens E71 v45 firmware")
	end = start + TABLE_WORDS * 2
	table = flash[start:end]
	if sha256(table).hexdigest() != INSTRUMENTS:
		raise ValueError("incompatible or damaged Siemens instrument table")
	bank = flash[end:end + BANK_WORDS * 2]
	if sha256(bank).hexdigest() != BANK:
		raise ValueError("incompatible or damaged Siemens MIDI bank")
	synth = flash[pitch:pitch + SYNTH_SIZE]
	if sha256(synth).hexdigest() != SYNTH:
		raise ValueError("incompatible or damaged Siemens MIDI synthesis tables")
	return table, bank, synth


def write_values(path, words):
	content = "".join(", ".join(f"0x{w:04x}" for w in words[i:i + 12]) + ",\n"
		for i in range(0, len(words), 12))
	if not path.exists() or path.read_text() != content:
		path.write_text(content)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("include", type=Path)
	args = parser.parse_args()
	try:
		table, bank, synth = extract(args.fullflash.read_bytes())
		pitch = PITCH.unpack_from(synth)
		bend = BEND.unpack_from(synth, PITCH.size)
		args.include.mkdir(parents=True, exist_ok=True)
		write_values(args.include / "el71-instruments.inc", struct.unpack(f"<{TABLE_WORDS}H", table))
		write_values(args.include / "el71-midi.inc", struct.unpack(f"<{BANK_WORDS}H", bank))
		write_values(args.include / "el71-pitch.inc", pitch)
		write_values(args.include / "el71-bend.inc", bend)
		write_values(args.include / "el71-drums.inc", synth[DRUMS_OFFSET:VELOCITY_OFFSET])
		write_values(args.include / "el71-velocity.inc", synth[VELOCITY_OFFSET:])
	except (OSError, ValueError) as error:
		parser.error(str(error))


if __name__ == "__main__":
	main()
