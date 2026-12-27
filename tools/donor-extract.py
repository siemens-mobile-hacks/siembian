#!/usr/bin/env python3
"""Unpack a Nokia BB5 S60 firmware package (FPSX files) into what the hybrid ROM build takes.

The N73 RM-133 v4.0839.42 build takes core.rom and the files from the ROFS and ROFx images.
The E50 RM-170 v07.36 build takes core.rom and one combined ROFS volume.
"""
import argparse
import glob
import os
import struct
import zlib
from collections.abc import Callable, Iterator
from pathlib import Path

from rofs import portrait_wsini, route_midi, single_acm_port

BLOCK_CODE = 0x17
BLOCK_CERT = 0x27
BLOCK_CORE_CERT = 0x28
BLOCK_USER_AREA = 0x2E
BLOCK_LENGTH_OFFSET = {
	BLOCK_CODE: 6,
	BLOCK_CERT: 37,
	BLOCK_CORE_CERT: 37,
	BLOCK_USER_AREA: 17,
}
# The core image is a header of 0x3D0 bytes, then raw deflate; the XIP ROM starts 0x30 bytes into the output
CORE_HEADER = 0x3D0
CORE_ROM_START = 0x30


class Group:
	"""The blocks an FPSX certificate block heads: the certificate's data and the code blocks after it."""

	def __init__(self) -> None:
		self.certificate = b""
		self.code: list[tuple[int, bytes]] = []


def read_blocks(path: str) -> Iterator[tuple[int, bytes, int, bytes]]:
	data = Path(path).read_bytes()
	if len(data) < 5 or data[0] != 0xB2:
		raise SystemExit(f"{path}: not an FPSX file")
	pos = 5 + struct.unpack(">I", data[1:5])[0]
	if pos > len(data):
		raise SystemExit(f"{path}: truncated FPSX header")
	while pos < len(data):
		if len(data) - pos < 5:
			raise SystemExit(f"{path}: truncated FPSX block header")
		block_type, header_size = data[pos + 2], data[pos + 3]
		if pos + 5 + header_size > len(data):
			raise SystemExit(f"{path}: truncated FPSX block header")
		header = data[pos + 4:pos + 4 + header_size]
		pos += 5 + header_size
		fields = BLOCK_LENGTH_OFFSET.get(block_type)
		if fields is None:
			length, offset = 0, 0
		else:
			if header_size < fields + 8:
				raise SystemExit(f"{path}: short FPSX block header for type {block_type:#x}")
			length, offset = struct.unpack_from(">II", header, fields)
		if pos + length > len(data):
			raise SystemExit(f"{path}: truncated FPSX block")
		yield block_type, header, offset, data[pos:pos + length]
		pos += length


def read_groups(path: str, groups: dict[str, Group]) -> None:
	group = Group()
	for kind, header, offset, data in read_blocks(path):
		if kind in (BLOCK_CERT, BLOCK_CORE_CERT):
			group = groups.setdefault(header[20:32].rstrip(b"\0 ").decode("ascii"), Group())
			group.certificate = data
		elif kind == BLOCK_CODE:
			group.code.append((offset, data))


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


def rofs_entry(image: bytes, pos: int, end: int) -> tuple[int, int, int, str]:
	"""A ROFS directory entry (fileserver/inc/rofs.h): its size, the file's size and address, and its name."""
	if pos + 30 > end:
		raise SystemExit("truncated ROFS entry")
	size, = struct.unpack_from("<H", image, pos)
	name_offset, _att, file_size, file_address, _att_extra, name_length = struct.unpack_from("<BBIIBB", image, pos + 18)
	name_end = name_offset + 2 * name_length
	if name_offset < 30 or name_end > size or pos + name_end > end:
		raise SystemExit("invalid ROFS name extent")
	if pos + size > ((end + 3) & ~3):
		raise SystemExit("invalid ROFS entry extent")
	name = image[pos + name_offset:pos + name_end].decode("utf-16le")
	if not name or name in (".", "..") or "/" in name or "\\" in name:
		raise SystemExit(f"invalid ROFS entry name {name!r}")
	return size, file_size, file_address, name


def rofs_files(image: bytes, base: int) -> Iterator[tuple[str, int, int, int]]:
	seen = set()

	def walk(directory: int, path: str) -> Iterator[tuple[str, int, int, int]]:
		if directory in seen or directory < image[4] or directory + 12 > len(image):
			raise SystemExit("invalid ROFS directory address")
		seen.add(directory)
		dir_size, _pad, first, files, length = struct.unpack_from("<HBBII", image, directory)
		if first < 12 or first > dir_size or directory + dir_size > len(image):
			raise SystemExit("invalid ROFS directory extent")
		pos = directory + first
		while pos < directory + dir_size:
			size, _, address, name = rofs_entry(image, pos, directory + dir_size)
			yield from walk(address - base, f"{path}/{name}")
			pos += size
		pos = files - base
		end = pos + length
		if length and (pos < 0 or end > len(image)):
			raise SystemExit("invalid ROFS file list")
		while pos < end:
			size, file_size, address, name = rofs_entry(image, pos, end)
			if address >= base:
				if address - base + file_size > len(image):
					raise SystemExit(f"invalid ROFS file extent for {name!r}")
				yield f"{path}/{name}", pos, address - base, file_size
			pos += size

	yield from walk(image[4], "")


def write_rofs(image: bytes, out: str) -> int:
	tree_address, = struct.unpack_from("<I", image, 8)
	count = 0
	for path, _, offset, size in rofs_files(image, tree_address - image[4]):
		target = Path(out + path)
		target.parent.mkdir(parents=True, exist_ok=True)
		target.write_bytes(image[offset:offset + size])
		count += 1
	return count


def fix_sip_push_start(core: bytearray) -> None:
	"""Register for rendezvous before resuming the RM-170 v07.36 MIDP2SipPush server thread."""
	offset = 0x130F1F6
	original = bytes.fromhex("47a8 00f060ec 03a9 47a8 0496 00f04cec")
	if core[offset:offset + len(original)] != original:
		raise SystemExit("unexpected RM-170 MIDP2SipPush.dll startup sequence")
	# The original Resume can run the child past its only signal. Keep both BLX targets at their original veneers.
	core[offset:offset + len(original)] = bytes.fromhex("03a9 47a8 0496 00f04eec 47a8 00f05cec")


def fix_adn_write(core: bytearray) -> None:
	"""Use NOKIATSY's direct write path so an interrupted ADN edit cannot erase the old entry first."""
	offset = 0x1C8D74
	original = bytes.fromhex("072f a980 07d1 4262 0b00 0498 0299 3a00 fff7 31fe bbe7 0b04 0121 4162 026b 0092 1b14 0498 0299 3a00 fff7 e4fc")
	if core[offset:offset + len(original)] != original:
		raise SystemExit("unexpected RM-170 NOKIATSY.dll phonebook write sequence")
	# BNE to B at F81C8D78. Explicit deletion still enters at F81C8D7E.
	core[offset + 4:offset + 6] = bytes.fromhex("07e0")


def use_simba_mass_storage(core: bytearray) -> None:
	"""Make RM-170 UsbWatcher.exe use the mass storage and FAT file systems of Simba.

	The MSFS.FSY of the donor's ROFS would hide a file of that name in the ROM. The name of FAT is compared by case.
	"""
	for offset, original, name in ((0x1990624, "MSFS.FSY", "UMSC.FSY"), (0x199066C, "Fat", "FAT")):
		literal = struct.pack("<I", len(original)) + original.encode("utf-16le")
		if core[offset - 4:offset - 4 + len(literal)] != literal:
			raise SystemExit(f"unexpected RM-170 UsbWatcher.exe name {original}")
		core[offset:offset + 2 * len(name)] = name.encode("utf-16le")


def replace_rofs_file(volume: bytearray, base: int, size: int, path: str, transform: Callable[[bytes], bytes]) -> None:
	"""Transform a file of the ROFS image that takes `size` bytes of the volume at `base`. It must not grow."""
	image = bytes(volume[base:base + size])
	found = [file for file in rofs_files(image, base) if file[0].lower() == path]
	if len(found) != 1:
		raise SystemExit(f"RM-170 {path} missing")
	_, entry, offset, length = found[0]
	content = transform(image[offset:offset + length])
	if len(content) > length:
		raise SystemExit(f"{path} exceeds its ROFS slot")
	struct.pack_into("<I", volume, base + entry + 20, len(content))
	volume[base + offset:base + offset + len(content)] = content


def extract_rm170(package: Path, out: Path) -> None:
	"""RM-170 v07.36 has uncompressed XIP at NOR offset 0x381000 and ROFS/ROFx on the second flash."""
	nor = bytearray()
	volume = bytearray()
	for filename in ("RM170p_0736.C01", "RM170p_0736.L14"):
		for kind, header, offset, block in read_blocks(str(package / filename)):
			if kind != BLOCK_CODE:
				continue
			if header[1] == 0 and offset >= 0x380400:
				if offset != 0x380400 + len(nor):
					raise SystemExit("non-contiguous RM-170 core")
				nor.extend(block)
			elif header[1] == 3:
				if offset < len(volume) or offset + len(block) > 0x3600000:
					raise SystemExit("invalid RM-170 ROFS block")
				volume.extend(b"\xff" * (offset - len(volume)))
				volume.extend(block)
	core = nor[0xC00:]
	if len(core) != 0x1A27000 or struct.unpack_from("<II", core, 0x8C) != (0xF8000000, 0x1B00000):
		raise SystemExit("invalid RM-170 XIP ROM")
	if len(volume) < 48 or volume[:4] != b"ROFS":
		raise SystemExit("invalid RM-170 ROFS volume")
	extension, = struct.unpack_from("<I", volume, 44)
	if extension + 48 > len(volume) or volume[extension:extension + 4] != b"ROFx":
		raise SystemExit("missing RM-170 ROFx extension")
	image_size, = struct.unpack_from("<I", volume, extension + 36)
	if image_size < 48 or extension + image_size > len(volume):
		raise SystemExit("truncated RM-170 ROFx extension")
	replace_rofs_file(volume, extension, image_size, "/system/data/wsini.ini", portrait_wsini)
	replace_rofs_file(volume, extension, image_size, "/private/10009d8f/ecom.spi", route_midi)
	replace_rofs_file(volume, 0, extension, "/private/101fe1db/numberofacmfunctions.ini", single_acm_port)

	fix_sip_push_start(core)
	fix_adn_write(core)
	use_simba_mass_storage(core)
	(out / "core.rom").write_bytes(core)
	(out / "rofs.img").write_bytes(volume)


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("package", help="directory containing the donor firmware package")
	parser.add_argument("out")
	parser.add_argument("--rm170", action="store_true", help="extract RM-170 v07.36 as core.rom and rofs.img")
	args = parser.parse_args()
	os.makedirs(args.out, exist_ok=True)
	if args.rm170:
		extract_rm170(Path(args.package), Path(args.out))
		return

	groups: dict[str, Group] = {}
	for path in sorted(glob.glob(os.path.join(args.package, "*"))):
		if os.path.splitext(path)[1].lower() in (".fpsx", ".c00", ".v08"):
			read_groups(path, groups)

	if not {"SOS*CORE", "SOS+ROFS", "SOS+ROFX"}.issubset(groups):
		raise SystemExit("missing N73 firmware images, use --rm170 for the E50 package")
	core = unpack_core(groups["SOS*CORE"])
	open(os.path.join(args.out, "core.rom"), "wb").write(core)
	print(f"core.rom: {len(core)} bytes")
	for name, group in (("rofs", "SOS+ROFS"), ("rofx", "SOS+ROFX")):
		image = assemble(groups[group].code)
		print(f"{name}: {write_rofs(image, os.path.join(args.out, name))} files")


if __name__ == "__main__":
	main()
