#!/usr/bin/env python3
"""Add ECom plugins to the registry of the RM-170 ROFS volume: ECom ignores the plugins of a ROM that are not in it."""
import argparse
import importlib
import os
import struct

donor_extract = importlib.import_module("donor-extract")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESOURCES = os.path.join(ROOT, "build", "epoc32", "data", "z", "resource", "plugins")
REGISTRY = "/private/10009d8f/ecom.spi"
ROFX_ADDRESS_FIELD = 44
FILE_SIZE_FIELD = 20
BLOCK_SIZE = 4


def spi_entry(plugin: str) -> bytes:
	"""A record of a static plugin information file: the lengths of the name and of the resource, then both of them."""
	with open(os.path.join(RESOURCES, plugin.lower() + ".rsc"), "rb") as file:
		resource = file.read()
	entry = struct.pack("<II", len(plugin), len(resource)) + plugin.encode("ascii") + resource
	return entry + bytes(-len(entry) % BLOCK_SIZE)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("rofs", help="ROFS volume with its ROFx extension, changed in place")
	parser.add_argument("plugin", nargs="+", help="name of a plugin DLL without its extension")
	args = parser.parse_args()

	with open(args.rofs, "rb") as file:
		volume = bytearray(file.read())
	extension, = struct.unpack_from("<I", volume, ROFX_ADDRESS_FIELD)
	files = {path.lower(): (entry, offset, size)
		for path, entry, offset, size in donor_extract.rofs_files(bytes(volume[extension:]), extension)}
	entry, offset, size = files[REGISTRY]
	registry = volume[extension + offset:extension + offset + size]
	registry += b"".join(spi_entry(plugin) for plugin in args.plugin)

	# The registry has no room to grow, so it moves to the end of the volume.
	volume += bytes(-len(volume) % BLOCK_SIZE)
	struct.pack_into("<II", volume, extension + entry + FILE_SIZE_FIELD, len(registry), len(volume))
	volume += registry
	with open(args.rofs, "wb") as file:
		file.write(volume)
	print(f"registered {', '.join(args.plugin)}")


if __name__ == "__main__":
	main()
