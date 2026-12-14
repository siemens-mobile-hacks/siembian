"""Check the supplied v45 firmware and MIDI include generation."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from el71_audio import extract


def reject(data, message):
	try:
		extract(data)
	except ValueError as error:
		assert message in str(error), error
	else:
		raise AssertionError("invalid firmware accepted")


flash = bytearray(Path(sys.argv[1]).read_bytes())
table, bank, synth = extract(flash)
indices = struct.unpack_from("<2304H", table)
assert set(indices) == {0, *range(2304, 4397, 7)}
for program in range(128):
	for index in indices[program * 6:program * 6 + 6]:
		assert index, program
		if table[index * 2 + 1] & 127 == 127:
			break
	else:
		raise AssertionError(f"Program {program} has no zone covering key 127")
assert len(table) == 8794
assert len(bank) == 10938
assert bank[:8] == bytes.fromhex("44 00 00 00 0c 02 3f 00")
words = struct.unpack("<5469H", bank)
offset = 0
for instrument in range(34):
	assert words[offset + 1] == instrument
	offset += words[offset] + 1
assert offset == len(words)
assert struct.unpack_from("<13I", synth) == (345, 365, 387, 410, 435, 460, 488, 517, 547, 580, 615, 651, 690)
bend = struct.unpack_from("<1001H", synth, 52)
assert bend[0] == 1000 and bend[-1] == 2000 and sorted(bend) == list(bend)
tools = Path(__file__).resolve().parent
scripts = tools.parent / "baseport/siemens/dsp"
if flash.startswith(b"SIEMENS\0EL71\0", 0x81084):
	script = (scripts / "el71-audio.bin").read_bytes()
	assert flash[0x81112e:0x81112e + 0x3836 * 2] == script
else:
	script = (scripts / "e71-audio.bin").read_bytes()
	assert flash[0x80a686:0x80a686 + 26246] == script

with tempfile.TemporaryDirectory() as output:
	include = Path(output) / "epoc32/include"
	cmd = [sys.executable, tools / "el71_audio.py", sys.argv[1], include]
	subprocess.run(cmd, check=True)
	expected = {
		"instruments": table, "midi": bank, "pitch": synth[:52],
		"bend": synth[52:-174], "drums": synth[-174:-127], "velocity": synth[-127:],
	}
	stamps = {}
	for name, data in expected.items():
		path = include / f"el71-{name}.inc"
		values = [int(value, 16) for value in path.read_text().strip().rstrip(",").split(",")]
		width = "B" if name in ("velocity", "drums") else "I" if name == "pitch" else "H"
		assert struct.pack(f"<{len(values)}{width}", *values) == data, name
		stamps[path] = path.stat().st_mtime_ns
	subprocess.run(cmd, check=True)
	assert all(path.stat().st_mtime_ns == stamp for path, stamp in stamps.items())

flash[0x81082] = ord("4")
reject(flash, "v45 firmware")
flash[0x81082] = ord("5")
reject(flash[:1024], "64 MiB")
for position, message in (
	(flash.index(synth), "synthesis tables"),
	(flash.index(bank) + len(bank) - 1, "MIDI bank"),
	(flash.index(table), "instrument table"),
):
	flash[position] ^= 1
	reject(flash, message)
	flash[position] ^= 1
