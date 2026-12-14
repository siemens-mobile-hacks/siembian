#!/usr/bin/env python3
"""Write the obey lines that put a donor's ROFS and ROFX files (unpacked by donor-extract.py) into our ROM part.

The executables that the donor's core ROM does not have go to \\sys\\bin, the other files where they were; ROFX
wins over ROFS. Media, installation packages and the languages but English stay out, to keep the ROM small.
The window server configuration is the donor's for our display, written to --wsini.
"""
import argparse
import os
from pathlib import Path

from romlink import Rom, ROM_BASE
from rofs import portrait_wsini, route_midi

SKIP_EXTENSIONS = {
	"aac", "wav", "m4a", "mp3", "amr", "mid", "rng", "3gp", "mp4", "mxmf", "awb", "sis",
	"r02", "r03", "r04", "r37", "h01", "h02", "h03", "h04", "h37",
}

ECOM_PATH = "private/10009d8f/ecom.spi"
WSINI_PATH = "system/data/wsini.ini"


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("donor", help="directory donor-extract.py wrote")
	parser.add_argument("--skip", action="append", default=[], help="a donor file name to leave out")
	parser.add_argument("--wsini", required=True, help="where to write the window server configuration")
	parser.add_argument("--ecom", help="write the ECom registry for the Siemens MIDI controller")
	args = parser.parse_args()

	core = Rom(open(os.path.join(args.donor, "core.rom"), "rb").read(), ROM_BASE)
	core_names = {path[-1].lower() for path, *_ in core.files()}
	skip = {name.lower() for name in args.skip}
	files: dict[str, tuple[str, str]] = {}
	for part in ("rofs", "rofx"):
		root = os.path.join(args.donor, part)
		for directory, _, names in os.walk(root):
			for name in names:
				source = os.path.join(directory, name)
				target = os.path.relpath(source, root)
				executable = target.lower().startswith("sys/bin/")
				if name.lower() in skip:
					continue
				if executable and name.lower() in core_names:
					continue
				if not executable and name.rsplit(".", 1)[-1].lower() in SKIP_EXTENSIONS:
					continue
				files[target.lower()] = (source, target)
	if args.ecom:
		controller = "sys/bin/baemmfmidicontroller.dll"
		if ECOM_PATH not in files or controller not in files:
			raise SystemExit("missing RM-133 MIDI controller or ECom registry")
		source, target = files[ECOM_PATH]
		Path(args.ecom).write_bytes(route_midi(Path(source).read_bytes()))
		files[ECOM_PATH] = (args.ecom, target)
		del files[controller]
	wsini_source, wsini_target = files.pop(WSINI_PATH)
	open(args.wsini, "wb").write(portrait_wsini(open(wsini_source, "rb").read()))
	files[WSINI_PATH] = (args.wsini, wsini_target)
	for key in sorted(files):
		source, target = files[key]
		print(f'data="{os.path.abspath(source)}"\t"\\{target.replace("/", chr(92))}"')


if __name__ == "__main__":
	main()
