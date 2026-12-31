#!/usr/bin/env python3
"""Unpack the Nokia E50 RM-170 v07.36 firmware package (FPSX files) into core.rom and one combined ROFS volume."""
import argparse
import shutil
import struct
from collections.abc import Callable, Iterator
from fnmatch import fnmatchcase
from pathlib import Path

from rofs import portrait_wsini, single_acm_port

BLOCK_CODE = 0x17
BLOCK_CERT = 0x27
BLOCK_CORE_CERT = 0x28
BLOCK_USER_AREA = 0x2E
OFFERED_LANGUAGES = ("01", "16")
# The browser and the Java runtime
FREE_RAM_REQUIREMENTS = ("0x1020724D,4200000", "0x101F9F6C,8000000")
FREE_RAM_NEEDED = 2500000
# Servers that start when a client connects to them
SERVERS_STARTED_ON_DEMAND = (b"DMUtilServer.exe", b"WimServer.exe")
RSC_COMPRESSED_RESOURCES_OFFSET = 19
BLOCK_LENGTH_OFFSET = {
	BLOCK_CODE: 6,
	BLOCK_CERT: 37,
	BLOCK_CORE_CERT: 37,
	BLOCK_USER_AREA: 17,
}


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


def rofs_entries(image: bytes, pos: int, end: int) -> Iterator[tuple[int, int, int, int, str]]:
	"""The entries of a ROFS directory or file list with their positions."""
	while pos < end:
		size, file_size, address, name = rofs_entry(image, pos, end)
		yield pos, size, file_size, address, name
		pos += size


def rofs_files(image: bytes, base: int) -> Iterator[tuple[str, int, int, int]]:
	seen = set()

	def walk(directory: int, path: str) -> Iterator[tuple[str, int, int, int]]:
		if directory in seen or directory < image[4] or directory + 12 > len(image):
			raise SystemExit("invalid ROFS directory address")
		seen.add(directory)
		dir_size, _pad, first, files, length = struct.unpack_from("<HBBII", image, directory)
		if first < 12 or first > dir_size or directory + dir_size > len(image):
			raise SystemExit("invalid ROFS directory extent")
		for _, _, _, address, name in rofs_entries(image, directory + first, directory + dir_size):
			yield from walk(address - base, f"{path}/{name}")
		pos = files - base
		end = pos + length
		if length and (pos < 0 or end > len(image)):
			raise SystemExit("invalid ROFS file list")
		for entry, _, file_size, address, name in rofs_entries(image, pos, end):
			if address >= base:
				if address - base + file_size > len(image):
					raise SystemExit(f"invalid ROFS file extent for {name!r}")
				yield f"{path}/{name}", entry, address - base, file_size

	yield from walk(image[4], "")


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


def remove_rofs_files(volume: bytearray, base: int, patterns: list[str]) -> dict[str, bytes]:
	"""Take the files that match the patterns out of the directory tree of the ROFS image at `base`.
	Return their contents by name.

	Their data is erased, so that it packs to almost nothing. The addresses of the other files do not change."""
	unused = set(patterns)
	removed = {}

	def walk(directory: int, path: str) -> None:
		dir_size, _pad, first, files, length = struct.unpack_from("<HBBII", volume, directory)
		for _, _, _, address, name in rofs_entries(volume, directory + first, directory + dir_size):
			walk(address, f"{path}/{name.lower()}")

		kept = bytearray()
		moved = {}
		for pos, size, file_size, address, name in rofs_entries(volume, files, files + length):
			matching = {pattern for pattern in patterns if fnmatchcase(f"{path}/{name.lower()}", pattern)}
			if matching:
				unused.difference_update(matching)
				removed[name] = bytes(volume[address:address + file_size])
				volume[address:address + file_size] = b"\xff" * file_size
			else:
				moved[(pos - files) // 4] = len(kept) // 4
				kept += volume[pos:pos + size]
		if len(kept) >= length:
			return
		volume[files:files + length] = kept + bytes(length - len(kept))
		struct.pack_into("<I", volume, directory + 8, len(kept))

		# The counts of the directories and the files follow a directory, then the offsets of all entries in words by name.
		index = directory + dir_size
		directory_count, file_count = struct.unpack_from("<HH", volume, index)
		index_format = f"<{file_count}H"
		file_offsets = index + 4 + 2 * directory_count
		offsets = [moved[offset]
			for offset in struct.unpack_from(index_format, volume, file_offsets) if offset in moved]
		if len(offsets) != len(moved):
			raise SystemExit(f"the ROFS index of {path} does not list all files")
		struct.pack_into("<H", volume, index + 2, len(offsets))
		struct.pack_into(index_format, volume, file_offsets, *offsets, *[0] * (file_count - len(offsets)))

	walk(base + volume[base + 4], "")
	if unused:
		raise SystemExit(f"no RM-170 file matches {', '.join(sorted(unused))}")
	return removed


def offered_languages(languages: bytes) -> bytes:
	"""Leave English, the default, and Russian: the resources of the other languages are not in the image."""
	lines = languages.decode("utf-16").splitlines()
	kept = [line for line in lines if line.split(",")[0] in OFFERED_LANGUAGES]
	if len(kept) != len(OFFERED_LANGUAGES):
		raise SystemExit(f"unexpected RM-170 languages {lines}")
	return "\r\n".join(kept).encode("utf-16")


def lower_free_ram_requirements(requirements: bytes) -> bytes:
	"""Let the browser and Java start with less free RAM. Their code, which the donor copies to RAM, runs in place."""
	text = requirements.decode("utf-16")
	for requirement in FREE_RAM_REQUIREMENTS:
		if text.count(requirement) != 1:
			raise SystemExit("unexpected RM-170 AppMemRequList.txt")
		text = text.replace(requirement, f"{requirement.split(',')[0]},{FREE_RAM_NEEDED}")
	return text.encode("utf-16")


def resource_runs(resource: bytes) -> list[bytes]:
	"""Split a resource with compressed text into its runs: text and other data by turns, text first."""
	runs = []
	pos = 0
	while pos < len(resource):
		length = resource[pos]
		pos += 1
		if length & 0x80:
			length = (length & 0x7F) << 8 | resource[pos]
			pos += 1
		runs.append(resource[pos:pos + length])
		pos += length
	return runs


def join_runs(runs: list[bytes]) -> bytes:
	resource = bytearray()
	for run in runs:
		resource += struct.pack(">H", 0x8000 | len(run)) if len(run) >= 0x80 else bytes([len(run)])
		resource += run
	return bytes(resource)


def start_servers_on_demand(starter: bytes) -> bytes:
	"""Take SERVERS_STARTED_ON_DEMAND out of the start-up lists in the resource file of Starter.

	A list is the 16-bit number of its entries and the entries: a 16-bit type, the name with its 8-bit length, and 6 bytes
	of parameters."""
	index, = struct.unpack_from("<H", starter, len(starter) - 2)
	offsets = struct.unpack_from(f"<{(len(starter) - index) // 2}H", starter, index)
	result = bytearray(starter[:offsets[0]])
	new_offsets = [offsets[0]]
	removed = set()
	for number, (start, end) in enumerate(zip(offsets, offsets[1:])):
		resource = starter[start:end]
		if starter[RSC_COMPRESSED_RESOURCES_OFFSET + number // 8] >> number % 8 & 1:
			runs = resource_runs(resource)
			for server in SERVERS_STARTED_ON_DEMAND:
				path = b"z:\\sys\\bin\\" + server
				if path not in runs:
					continue
				name = runs.index(path)
				runs[name - 1:name + 2] = [runs[name - 1][:-3] + runs[name + 1][6:]]
				count, = struct.unpack_from("<H", runs[1])
				runs[1] = struct.pack("<H", count - 1) + runs[1][2:]
				removed.add(server)
			resource = join_runs(runs)
		result += resource
		new_offsets.append(len(result))
	if len(removed) != len(SERVERS_STARTED_ON_DEMAND):
		raise SystemExit("unexpected RM-170 Starter_Arm.rsc")
	return bytes(result) + struct.pack(f"<{len(new_offsets)}H", *new_offsets)


def read_patterns(path: Path) -> list[str]:
	return [line for line in path.read_text().splitlines() if line and not line.startswith("#")]


def extract_rm170(package: Path, removed: list[str], in_place: list[str], out: Path) -> None:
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
	replace_rofs_file(volume, 0, extension, "/private/101fe1db/numberofacmfunctions.ini", single_acm_port)
	replace_rofs_file(volume, 0, extension, "/system/data/appmemrequlist.txt", lower_free_ram_requirements)
	replace_rofs_file(volume, extension, image_size, "/resource/bootdata/languages.txt", offered_languages)
	replace_rofs_file(volume, extension, image_size, "/resource/starter_arm.rsc", start_servers_on_demand)
	remove_rofs_files(volume, extension, removed)
	in_place_files = remove_rofs_files(volume, extension, in_place)

	fix_sip_push_start(core)
	fix_adn_write(core)
	(out / "core.rom").write_bytes(core)
	(out / "rofs.img").write_bytes(volume)
	in_place_dir = out / "in-place"
	shutil.rmtree(in_place_dir, ignore_errors=True)
	in_place_dir.mkdir()
	for name, content in in_place_files.items():
		(in_place_dir / name).write_bytes(content)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("package", type=Path, help="directory containing the donor firmware package")
	parser.add_argument("removed", type=Path, help="patterns of the ROFS files to leave out, one a line")
	parser.add_argument("in_place", type=Path, help="paths of the ROFS executables to extract for the ROM, one a line")
	parser.add_argument("out", type=Path)
	args = parser.parse_args()
	args.out.mkdir(parents=True, exist_ok=True)
	extract_rm170(args.package, read_patterns(args.removed), read_patterns(args.in_place), args.out)


if __name__ == "__main__":
	main()
