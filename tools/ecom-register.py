#!/usr/bin/env python3
"""Put ECom plugins into the registry of the RM-170 ROFS volume: ECom ignores the plugins of a ROM that are not in it.

The entry of a plugin replaces the one that the donor has under the same name. Plugins that are not in the image any more
leave the registry."""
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
REGISTRY_HEADER_SIZE = 32


def spi_entry(plugin: str) -> bytes:
	"""A record of a static plugin information file: the lengths of the name and of the resource, then both of them."""
	with open(os.path.join(RESOURCES, plugin.lower() + ".rsc"), "rb") as file:
		resource = file.read()
	entry = struct.pack("<II", len(plugin), len(resource)) + plugin.encode("ascii") + resource
	return entry + bytes(-len(entry) % BLOCK_SIZE)


def replace(registry: bytes, plugin: str, entry: bytes) -> bytes:
	"""Put the entry in place of the one that the plugin has. An empty entry removes it."""
	pos = REGISTRY_HEADER_SIZE
	while pos < len(registry):
		name_size, resource_size = struct.unpack_from("<II", registry, pos)
		size = 8 + name_size + resource_size
		size += -size % BLOCK_SIZE
		if registry[pos + 8:pos + 8 + name_size].decode("ascii").lower() == plugin.lower():
			return registry[:pos] + entry + registry[pos + size:]
		pos += size
	if not entry:
		raise SystemExit(f"{plugin} is not in the ECom registry")
	return registry + entry


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("rofs", help="ROFS volume with its ROFx extension, changed in place")
	parser.add_argument("plugin", nargs="+", help="name of a plugin DLL without its extension")
	parser.add_argument("--remove", action="append", default=[], metavar="PLUGIN",
		help="take a plugin of the donor out of the registry")
	args = parser.parse_args()

	with open(args.rofs, "rb") as file:
		volume = bytearray(file.read())
	extension, = struct.unpack_from("<I", volume, ROFX_ADDRESS_FIELD)
	files = {path.lower(): (entry, offset, size)
		for path, entry, offset, size in donor_extract.rofs_files(bytes(volume[extension:]), extension)}
	entry, offset, size = files[REGISTRY]
	start = extension + offset
	registry = bytes(volume[start:start + size])
	for plugin in args.plugin:
		registry = replace(registry, plugin, spi_entry(plugin))
	for plugin in args.remove:
		registry = replace(registry, plugin, b"")

	if offset != max(file_offset for _, file_offset, _ in files.values()):
		raise SystemExit(f"{REGISTRY} is not the last file of the volume and has no room to grow")
	del volume[start:]
	struct.pack_into("<II", volume, extension + entry + FILE_SIZE_FIELD, len(registry), len(volume))
	volume += registry
	with open(args.rofs, "wb") as file:
		file.write(volume)
	print(f"registered {', '.join(args.plugin)}")


if __name__ == "__main__":
	main()
