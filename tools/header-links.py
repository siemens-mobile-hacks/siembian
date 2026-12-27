#!/usr/bin/env python3
"""Link headers under the names that #include lines use: the sources of Symbian were written for Windows, which ignores
the case of file names. The names are relative to the include directories, and the first directory with a header wins."""
import argparse
import os
import re
import shutil

INCLUDE_LINE = re.compile(rb'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


def files_below(directory):
	for path, _, names in os.walk(directory):
		for name in names:
			yield os.path.join(path, name)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("output", help="directory for the links, made anew")
	parser.add_argument("--source", action="append", default=[], help="directory of sources that include the headers")
	parser.add_argument("include", nargs="+", help="include directory")
	args = parser.parse_args()

	shutil.rmtree(args.output, ignore_errors=True)
	headers = {}
	names = set()
	for directory in args.include:
		for path in files_below(directory):
			headers.setdefault(os.path.relpath(path, directory).lower(), os.path.abspath(path))
	for directory in args.include + args.source:
		for path in files_below(directory):
			with open(path, "rb") as file:
				names.update(name.decode("latin-1").replace("\\", "/") for name in INCLUDE_LINE.findall(file.read()))

	for name in sorted(names):
		header = headers.get(name.lower())
		if not header or any(os.path.exists(os.path.join(directory, name)) for directory in args.include):
			continue
		link = os.path.join(args.output, name)
		os.makedirs(os.path.dirname(link), exist_ok=True)
		os.symlink(header, link)


if __name__ == "__main__":
	main()
