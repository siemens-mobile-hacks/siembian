#!/usr/bin/env python3
"""Unpack a Nokia BB5 S60 firmware package (FPSX files) into what the hybrid ROM build takes.

OUT gets core.rom (the XIP ROM of the core image), rofs/ (the files of the ROFS image) and rofx/ (the files the
ROFX image adds; it lists the ROFS files too). Tested with the N73 RM-133 v4.0839.42 package.
"""
import argparse
import glob
import os
import struct
import zlib

BLOCK_CODE = 0x17
BLOCK_CERT = 0x27
BLOCK_CORE_CERT = 0x28
BLOCK_USER_AREA = 0x2E
# The core image is a header of 0x3D0 bytes, then raw deflate; the XIP ROM starts 0x30 bytes into the output
CORE_HEADER = 0x3D0
CORE_ROM_START = 0x30


class Group:
	"""The blocks an FPSX certificate block heads: the certificate's data and the code blocks after it."""

	def __init__(self) -> None:
		self.certificate = b""
		self.code: list[tuple[int, bytes]] = []


def read_groups(path: str, groups: dict[str, Group]) -> None:
	"""Adds the blocks of an FPSX file to their groups, the code as (flash offset, data) in file order."""
	data = open(path, "rb").read()
	if data[0] != 0xB2:
		raise SystemExit(f"{path}: not an FPSX file")
	pos = 5 + struct.unpack(">I", data[1:5])[0]
	group = Group()
	while pos < len(data):
		block_type, header_size = data[pos + 2], data[pos + 3]
		header = data[pos + 4:pos + 4 + header_size]
		pos += 4 + header_size + 1
		if block_type == BLOCK_CODE:
			length, offset = struct.unpack(">II", header[6:14])
		elif block_type in (BLOCK_CERT, BLOCK_CORE_CERT):
			length, offset = struct.unpack(">II", header[37:45])
			group = groups.setdefault(header[20:32].rstrip(b"\0 ").decode("ascii"), Group())
			group.certificate = data[pos:pos + length]
		elif block_type == BLOCK_USER_AREA:
			length, offset = struct.unpack(">II", header[17:25])
		else:
			length, offset = 0, 0
		if block_type == BLOCK_CODE:
			group.code.append((offset, data[pos:pos + length]))
		pos += length


def assemble(blocks: list[tuple[int, bytes]]) -> bytes:
	"""The blocks of one image placed at their flash offsets."""
	low = min(offset for offset, _ in blocks)
	high = max(offset + len(data) for offset, data in blocks)
	image = bytearray(b"\xff" * (high - low))
	for offset, data in blocks:
		image[offset - low:offset - low + len(data)] = data
	return bytes(image)


def unpack_core(group: Group) -> bytes:
	"""The XIP ROM of the core image: its certificate block and code blocks, inflated after the header."""
	stream = group.certificate + b"".join(data for _, data in group.code)
	return zlib.decompressobj(-15).decompress(stream[CORE_HEADER:])[CORE_ROM_START:]


def rofs_entry(image: bytes, pos: int) -> tuple[int, int, int, str]:
	"""A ROFS directory entry (fileserver/inc/rofs.h): its size, the file's size and address, and its name."""
	size, = struct.unpack_from("<H", image, pos)
	name_offset, _att, file_size, file_address, _att_extra, name_length = struct.unpack_from("<BBIIBB", image, pos + 18)
	name = image[pos + name_offset:pos + name_offset + 2 * name_length].decode("utf-16le")
	return size, file_size, file_address, name


def write_rofs(image: bytes, out: str) -> int:
	"""Writes the files of a ROFS image (TRofsHeader). Its addresses start at its base, where its header is: an
	extension image (ROFX) also lists the files of the image it extends, below its base."""
	header_size = image[4]
	tree_address, = struct.unpack_from("<I", image, 8)
	base = tree_address - header_size
	count = 0

	def walk(dir_address: int, path: str) -> None:
		nonlocal count
		dir_pos = dir_address - base
		dir_size, _pad, first, files_address, files_size = struct.unpack_from("<HBBII", image, dir_pos)
		pos = dir_pos + first
		while pos < dir_pos + dir_size:
			size, _file_size, address, name = rofs_entry(image, pos)
			if size == 0:
				break
			walk(address, f"{path}/{name}")
			pos += size
		pos = files_address - base
		while pos < files_address - base + files_size:
			size, file_size, address, name = rofs_entry(image, pos)
			if size == 0:
				break
			if address >= base:
				target = f"{out}{path}/{name}"
				os.makedirs(os.path.dirname(target), exist_ok=True)
				open(target, "wb").write(image[address - base:address - base + file_size])
				count += 1
			pos += size

	walk(tree_address, "")
	return count


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("package", help="directory with the firmware's .fpsx (or .C00) and ROFX (.V08) files")
	parser.add_argument("out")
	args = parser.parse_args()

	groups: dict[str, Group] = {}
	for path in sorted(glob.glob(os.path.join(args.package, "*"))):
		if os.path.splitext(path)[1].lower() in (".fpsx", ".c00", ".v08"):
			read_groups(path, groups)
	os.makedirs(args.out, exist_ok=True)

	core = unpack_core(groups["SOS*CORE"])
	open(os.path.join(args.out, "core.rom"), "wb").write(core)
	print(f"core.rom: {len(core)} bytes")
	for name, group in (("rofs", "SOS+ROFS"), ("rofx", "SOS+ROFX")):
		image = assemble(groups[group].code)
		print(f"{name}: {write_rofs(image, os.path.join(args.out, name))} files")


if __name__ == "__main__":
	main()
