#!/usr/bin/env python3
"""Link an EKA2 XIP core ROM of another device with a rombuild ROM of ours into one moving-model ROM.

The donor ROM keeps its user-side files at their addresses. Its kernel side and every file that one of
ours replaces (executables by name, other files by path) are dropped. Each reference of a kept donor
file to a dropped user-side DLL (resolved import slots, vtable entries and TDllRefTable entries) is
redirected by export ordinal to our DLL of the same name. Our files import donor DLLs through the stubs
of mmpbuild.py in \\donor, whose exports are replaced by those of the donor DLL. Our ROM is built by
rombuild at a linear base above the donor ROM; its bootstrap and header become the start of the result,
and a merged root directory and exception search table are appended. The E32Image files of --in-place
are linked against that ROM by rombuild, as an extension ROM, to run in place too.
Layouts follow kernel/eka/include/e32rom.h and rombuild r_dir.cpp / r_rom.cpp.
"""
import argparse
import bisect
import re
import struct
import subprocess
from pathlib import Path

import rofs

ROM_BASE = 0xF8000000
KENTRY_ATT_DIR = 0x10
HDR = {
	"iRestartVector": 0x7C, "iRomBase": 0x8C, "iRomSize": 0x90, "iRomRootDirectoryList": 0x94,
	"iKernDataAddress": 0x98, "iKernelLimit": 0x9C, "iPrimaryFile": 0xA0, "iSecondaryFile": 0xA4,
	"iCheckSum": 0xA8, "iRomExceptionSearchTable": 0xBC, "iVariantFile": 0xCC, "iExtensionFile": 0xD0,
	"iUserDataAddress": 0xDC, "iTotalUserDataSize": 0xE0,
	"iCompressedSize": 0xF0, "iUncompressedSize": 0xF4,
}
IMG_ENTRY_POINT = 0x10
IMG_CODE_ADDRESS = 0x14
IMG_DATA_ADDRESS = 0x18
IMG_CODE_SIZE = 0x1C
IMG_DATA_SIZE = 0x24
IMG_BSS_SIZE = 0x28
IMG_DLL_REF_TABLE = 0x38
IMG_FLAGS = 0x58
IMG_EXPORT_DIR_COUNT = 0x3C
IMG_EXPORT_DIR = 0x40
IMG_DATA_BSS_LINEAR_BASE = 0x60
IMG_NEXT_EXTENSION = 0x64
IMG_HARDWARE_VARIANT = 0x68
IMG_EXCEPTION_DESCRIPTOR = 0x74
IMG_HEADER_SIZE = 0x78
UID_DLL = 0x10000079
UID_EXECUTABLE_TYPES = (UID_DLL, 0x1000007A)
E32IMAGE_SIGNATURE = 0x434F5045
KROM_IMAGE_FLAGS_KERNEL_MASK = 0xF0000000
# LDR PC, [PC, #-4]: the import stub of a DLL, with the address of the export in the next word
ARM_IMPORT_STUB = 0xE51FF004
VTABLE_ADDEND_MAX = 0x40
EXCEPTION_DESCRIPTOR_RO_SEGMENT_LIMIT = 12
EXTENSION_ROOT_DIRECTORY_LIST = 0x0C
EXTENSION_SIZE_LIMIT = 0x1000000


class Rom:
	def __init__(self, data: bytes, base: int) -> None:
		self.data = data
		self.base = base

	def contains(self, addr: int) -> bool:
		return self.base <= addr < self.base + len(self.data)

	def u32(self, addr: int) -> int:
		return struct.unpack_from("<I", self.data, addr - self.base)[0]

	def header(self, field: str) -> int:
		return self.u32(self.base + HDR[field])

	def files(self) -> list:
		"""Every file entry of the first root directory as (path, entry address, size, file address, att)."""
		root_dir = self.u32(self.header("iRomRootDirectoryList") + 8)
		found = []
		self._walk(root_dir, (), found, set())
		return found

	def _walk(self, dir_addr: int, path: tuple, found: list, seen: set) -> None:
		if dir_addr in seen:
			return
		seen.add(dir_addr)
		size = self.u32(dir_addr)
		p = dir_addr + 4
		while p < dir_addr + 4 + size:
			esize, addr, att, nlen = struct.unpack_from("<iIBB", self.data, p - self.base)
			name = self.data[p - self.base + 10:p - self.base + 10 + 2 * nlen].decode("utf-16le")
			if att & KENTRY_ATT_DIR:
				self._walk(addr, path + (name,), found, seen)
			else:
				found.append((path + (name,), p, esize, addr, att))
			p += (10 + 2 * nlen + 3) & ~3


def is_executable(rom: Rom, addr: int, size: int) -> bool:
	"""Whether a file is an XIP image; an E32Image file kept as data (loaded into RAM) is not."""
	return size >= IMG_HEADER_SIZE and rom.u32(addr) in UID_EXECUTABLE_TYPES and \
		rom.u32(addr + IMG_ENTRY_POINT) != E32IMAGE_SIGNATURE


def exports(rom: Rom, img: int) -> list:
	count = rom.u32(img + IMG_EXPORT_DIR_COUNT)
	table = rom.u32(img + IMG_EXPORT_DIR)
	return [rom.u32(table + 4 * i) for i in range(count)]


def is_kernel_side(rom: Rom, img: int) -> bool:
	return bool(rom.u32(img + IMG_FLAGS) & KROM_IMAGE_FLAGS_KERNEL_MASK)


def image_end(rom: Rom, img: int) -> int:
	return rom.u32(img + IMG_CODE_ADDRESS) + rom.u32(img + IMG_CODE_SIZE)


def dll_refs(rom: Rom, img: int) -> list:
	table = rom.u32(img + IMG_DLL_REF_TABLE)
	if not table:
		return []
	count = struct.unpack_from("<H", rom.data, table - rom.base + 2)[0]
	return [(table + 4 + 4 * i, rom.u32(table + 4 + 4 * i)) for i in range(count)]


def image_words(rom: Rom, img: int):
	"""Offsets of the words of the code (text + constant data) and initialised data of an image."""
	for start_field, size_field in ((IMG_CODE_ADDRESS, IMG_CODE_SIZE), (IMG_DATA_ADDRESS, IMG_DATA_SIZE)):
		start = rom.u32(img + start_field)
		size = struct.unpack_from("<i", rom.data, img - rom.base + size_field)[0]
		if size <= 0 or not rom.contains(start):
			continue
		for addr in range(start, start + size - 3, 4):
			yield addr


def is_thumb_bl_within(rom: Rom, img: int, word_addr: int, value: int) -> bool:
	"""Check both alignments of a Thumb call overlapping a relocation candidate."""
	start = rom.u32(img + IMG_CODE_ADDRESS)
	end = image_end(rom, img)
	if not start <= word_addr < end or rom.u32(word_addr - 4) == ARM_IMPORT_STUB:
		return False
	if (value & 0xE800F800) != 0xE800F000:
		if word_addr < start + 2 or (value & 0xE800) != 0xE800:
			return False
		word_addr -= 2
		value = rom.u32(word_addr)
		if (value & 0xF800) != 0xF000:
			return False
	offset = ((value & 0x7FF) << 12) | (((value >> 16) & 0x7FF) << 1)
	if offset & 0x400000:
		offset -= 0x800000
	target = word_addr + 4 + offset
	if not (value & 0x10000000):
		target &= ~3
	return start <= target < end


def def_ordinals(path: str) -> dict:
	"""Export names of a .def file and their ordinals, without the ABSENT ones."""
	ordinals = {}
	for line in open(path):
		match = re.match(r"\s*(\S+)\s+@\s*(\d+)(.*)", line)
		if match and "ABSENT" not in match.group(3):
			ordinals[match.group(1)] = int(match.group(2))
	return ordinals


def donor_aliases(args, donor, donor_files, ours, ours_files, keep_both):
	aliases = {}
	if not args.rename_donor:
		return aliases

	occupied = {part.lower() for path, *_ in donor_files + ours_files for part in path}
	occupied.update(args.rename_prefix.lower() + name for name in keep_both)
	for name, alias in args.rename_donor:
		name = name.lower()
		key = alias.lower()
		if not alias or alias in (".", "..") or any(c in alias for c in "/\\:\0") or key in occupied:
			raise SystemExit(f"invalid or duplicate donor alias {alias}")
		sources = [(path, addr) for path, _, size, addr, _ in donor_files
			if path[-1].lower() == name and is_executable(donor, addr, size)]
		targets = [addr for path, _, size, addr, _ in ours_files
			if path[-1].lower() == name and is_executable(ours, addr, size)]
		if len(sources) != 1 or len(targets) != 1 or name in keep_both:
			raise SystemExit(f"expected a unique pair of executables for {name}")
		path, addr = sources[0]
		if path in aliases or is_kernel_side(donor, addr):
			raise SystemExit(f"cannot retain donor executable {name}")
		aliases[path] = alias
		occupied.add(key)
	return aliases


def has_static_data(rom: Rom, img: int) -> bool:
	return rom.u32(img + IMG_DATA_SIZE) != 0 or rom.u32(img + IMG_BSS_SIZE) != 0


def donor_imports(donor, donor_files, ours, ours_files, stubs) -> dict:
	"""The words of our images that refer to a stub, with the address in the donor DLL that belongs there."""
	donor_images = {f[0][-1].lower(): f[3] for f in donor_files if is_executable(donor, f[3], f[2])}
	targets = {}
	for path, _, _, stub, _ in stubs:
		name = path[-1].lower()
		if name not in donor_images:
			raise SystemExit(f"the donor has no {name}")
		image = donor_images[name]
		donor_exports = exports(donor, image)
		for ordinal, value in enumerate(exports(ours, stub), 1):
			if not value:
				continue
			if ordinal > len(donor_exports) or not donor_exports[ordinal - 1]:
				raise SystemExit(f"{name} of the donor has no export {ordinal}")
			targets[value] = donor_exports[ordinal - 1]
		# The images whose static data the kernel must set up before a process may call the DLL
		initialised = [target for _, target in dll_refs(donor, image)]
		if has_static_data(donor, image):
			initialised.append(image)
		if len(initialised) != int(has_static_data(ours, stub)):
			raise SystemExit(f"{name} needs static data of {len(initialised)} donor images, unlike its import library")
		if initialised:
			targets[stub] = initialised[0]

	words = {}
	for _, _, size, image, _ in ours_files:
		if not is_executable(ours, image, size):
			continue
		for slot, target in dll_refs(ours, image):
			if target in targets:
				words[slot] = targets[target]
		for word in image_words(ours, image):
			value = ours.u32(word)
			if value in targets and not is_thumb_bl_within(ours, image, word, value):
				words[word] = targets[value]
	return words


def dll_data_base(images: list, top: int) -> int:
	"""The lowest address of the static data that the user-side DLLs of the ROM have below `top`."""
	return min((rom.u32(addr + IMG_DATA_BSS_LINEAR_BASE) for rom, addr in images
		if rom.u32(addr) == UID_DLL and not is_kernel_side(rom, addr) and has_static_data(rom, addr)), default=top)


def link_in_place(core: bytes, files: list, base: int, data_top: int, work: Path) -> tuple:
	"""Link E32Image files at `base` against the ROM `core` and return the extension ROM and the entries of the files."""
	core_image = work / "core.img"
	# rombuild identifies a core ROM by the TRomLoaderHeader that it puts before the image itself
	core_image.write_bytes(b"EPOC".ljust(8, b"\0") + b"ROM".ljust(248, b"\0") + core)
	image = work / "in-place.img"
	image.unlink(missing_ok=True)
	oby = work / "in-place.oby"
	oby.write_text("\n".join([
		f"extensionrom={image}",
		"version=0.01",
		f"romlinearbase={base:#x}",
		f"romsize={EXTENSION_SIZE_LIMIT:#x}",
		"romalign=0x10",
		"dataaddress=0x400000",
		f"dlldatatop={data_top:#x}",
		*(f"file={file} \\sys\\bin\\{file.name}" for file in files),
	]) + "\n")
	rombuild = Path(__file__).parent.parent / "build/hosttools/rombuild"
	subprocess.run([rombuild, f"-coreimage={core_image}", f"-logfile={work / 'in-place.log'}", oby], check=True)

	extension = Rom(image.read_bytes(), base)
	whole = bytearray(core[:base - ROM_BASE].ljust(base - ROM_BASE, b"\xff") + extension.data)
	struct.pack_into("<I", whole, HDR["iRomRootDirectoryList"], extension.u32(base + EXTENSION_ROOT_DIRECTORY_LIST))
	return extension, [f for f in Rom(bytes(whole), ROM_BASE).files() if f[3] >= base]


def main() -> None:
	parser = argparse.ArgumentParser()
	parser.add_argument("donor", help="donor XIP core ROM linked at 0xF8000000")
	parser.add_argument("ours", help="our rombuild ROM")
	parser.add_argument("output")
	parser.add_argument("--rofs", help="ROFS volume to compress and append to the ROM")
	parser.add_argument("--in-place", type=Path, metavar="DIRECTORY",
		help="E32Image files to link into \\sys\\bin of the ROM instead of loading them into RAM")
	parser.add_argument("--keep-both", action="append", default=[],
		help="a file name present in both ROMs that each side keeps for itself; ours gets the --rename prefix")
	parser.add_argument("--rename-donor", nargs=2, action="append", default=[], metavar=("NAME", "ALIAS"),
		help="retain a donor executable under a different ROM filename alongside a replacement")
	parser.add_argument("--rename-prefix", default="simba_")
	parser.add_argument("--share", action="append", nargs=3, default=[], metavar=("FILE", "DONOR_DEF", "OUR_DEF"),
		help="a --keep-both file whose donor exports with a name in both .def files go to our export of that name")
	parser.add_argument("--show-unknown", action="store_true",
		help="list the words that look like an address in a dropped DLL but match none of its exports")
	args = parser.parse_args()

	donor = Rom(open(args.donor, "rb").read(), ROM_BASE)
	ours_data = open(args.ours, "rb").read()
	ours = Rom(ours_data, struct.unpack_from("<I", ours_data, HDR["iRomBase"])[0])
	donor_files = donor.files()
	donor_end = ROM_BASE + max(len(donor.data), donor.header("iRomSize"))
	if args.rofs and len(donor.data) == 0x1A27000 and donor.header("iRomSize") == 0x1B00000:
		donor_end = ROM_BASE + len(donor.data)
		if any(addr + size > donor_end for _, _, size, addr, _ in donor_files if size):
			raise SystemExit("donor file extends beyond the XIP image")
	if ours.base < donor_end:
		raise SystemExit(f"our ROM base {ours.base:#x} overlaps the donor ROM, which ends at {donor_end:#x}")

	keep_both = {n.lower() for n in args.keep_both}
	stubs = [f for f in ours.files() if f[0][0].lower() == "donor"]
	ours_files = [f for f in ours.files() if f not in stubs]
	ours_by_name = {f[0][-1].lower(): f for f in ours_files if is_executable(ours, f[3], f[2])}
	ours_by_path = {"/".join(f[0]).lower(): f for f in ours_files if not is_executable(ours, f[3], f[2])}

	aliases = donor_aliases(args, donor, donor_files, ours, ours_files, keep_both)
	dropped = {}
	replaced = {}
	for f in donor_files:
		path, entry, size, addr, att = f
		name = path[-1].lower()
		executable = is_executable(donor, addr, size)
		if executable and is_kernel_side(donor, addr):
			dropped[addr] = f
		elif executable and name in ours_by_name and name not in keep_both and path not in aliases:
			dropped[addr] = f
			replaced[addr] = ours_by_name[name]
		elif not executable and "/".join(path).lower() in ours_by_path:
			dropped[addr] = f
			replaced[addr] = ours_by_path["/".join(path).lower()]

	redirect = {}
	for donor_img, our_file in replaced.items():
		if not is_executable(donor, donor_img, dropped[donor_img][2]):
			continue
		our_img = our_file[3]
		ours_exports = exports(ours, our_img)
		for ordinal, value in enumerate(exports(donor, donor_img)):
			if ordinal < len(ours_exports):
				redirect[value] = ours_exports[ordinal]
		redirect[donor_img] = our_img
	# Every image whose exports donor files may no longer reach directly: export value -> its file name
	target_exports = {}
	target_ranges = []
	for donor_img, f in dropped.items():
		if is_executable(donor, donor_img, f[2]):
			for value in exports(donor, donor_img):
				target_exports[value] = f[0][-1]
			target_ranges.append((donor_img, image_end(donor, donor_img)))

	shared_imgs = set()
	# Export directory entries of a shared donor image that the loader must resolve to ours, for the
	# binaries it links at run time (E32Image files loaded into RAM)
	shared_export_slots = []
	for name, donor_def, our_def in args.share:
		if name.lower() not in keep_both:
			raise SystemExit(f"--share {name} needs --keep-both {name}")
		donor_img = next(f[3] for f in donor_files if f[0][-1].lower() == name.lower())
		our_img = ours_by_name[name.lower()][3]
		donor_exports = exports(donor, donor_img)
		ours_exports = exports(ours, our_img)
		our_ordinals = def_ordinals(our_def)
		export_dir = donor.u32(donor_img + IMG_EXPORT_DIR)
		for export_name, ordinal in def_ordinals(donor_def).items():
			if export_name in our_ordinals and ordinal <= len(donor_exports) and donor_exports[ordinal - 1]:
				redirect[donor_exports[ordinal - 1]] = ours_exports[our_ordinals[export_name] - 1]
				shared_export_slots.append((export_dir + 4 * (ordinal - 1), ours_exports[our_ordinals[export_name] - 1]))
		for value in donor_exports:
			target_exports.setdefault(value, name)
		target_ranges.append((donor_img, image_end(donor, donor_img)))
		shared_imgs.add(donor_img)

	out = bytearray(donor.data)
	out += b"\xff" * (ours.base - ROM_BASE - len(out))
	out += ours.data

	def put32(addr: int, value: int) -> None:
		struct.pack_into("<I", out, addr - ROM_BASE, value)

	for slot, value in shared_export_slots:
		put32(slot, value)
	imports = donor_imports(donor, donor_files, ours, ours_files, stubs)
	for word, value in imports.items():
		put32(word, value)

	unresolved = {}
	unknown = {}
	patched = 0
	kept = [f for f in donor_files if f[3] not in dropped]
	sorted_exports = sorted(v for v in target_exports if v)
	target_ranges.sort()
	range_starts = [r[0] for r in target_ranges]
	for path, entry, size, addr, att in kept:
		if not is_executable(donor, addr, size):
			continue
		for slot, target in dll_refs(donor, addr):
			if target not in dropped:
				continue
			if target in redirect:
				put32(slot, redirect[target])
				patched += 1
			else:
				unresolved.setdefault("/".join(path), set()).add(dropped[target][0][-1])
		for word_addr in image_words(donor, addr):
			value = donor.u32(word_addr)
			r = bisect.bisect_right(range_starts, value) - 1
			if r < 0 or value >= target_ranges[r][1]:
				continue
			if target_ranges[r][0] == addr:
				continue
			shared = target_ranges[r][0] in shared_imgs
			if is_thumb_bl_within(donor, addr, word_addr, value):
				continue
			if not shared and donor.u32(word_addr - 4) == ARM_IMPORT_STUB and value not in target_exports:
				raise SystemExit(f"{'/'.join(path)} imports {value:#x}, which no replaced DLL exports")
			i = bisect.bisect_right(sorted_exports, value) - 1
			if i < 0 or value - sorted_exports[i] > VTABLE_ADDEND_MAX:
				if not shared:
					unknown.setdefault("/".join(path), set()).add(f"{value:#x}")
				continue
			target = sorted_exports[i]
			if target in redirect:
				put32(word_addr, redirect[target] + (value - target))
				patched += 1
			elif not shared:
				unresolved.setdefault("/".join(path), set()).add(target_exports[target])

	if unresolved:
		missing = "; ".join(f"{path} -> {', '.join(sorted(names))}" for path, names in sorted(unresolved.items()))
		raise SystemExit(f"our DLLs lack exports that donor files use: {missing}")

	# Merged root directory: the donor tree without dropped files, then ours, our --keep-both names renamed.
	tree = {}

	def add(path: tuple, entry_fields: tuple) -> None:
		node = tree
		for part in path[:-1]:
			key = part.lower()
			if key not in node:
				node[key] = (part, {})
			node = node[key][1]
		node[path[-1].lower()] = (path[-1], entry_fields)

	for path, entry, size, addr, att in kept:
		if path in aliases:
			path = path[:-1] + (aliases[path],)
		add(path, (size, addr, att))
	for path, entry, size, addr, att in ours_files:
		name = path[-1]
		if name.lower() in keep_both:
			name = args.rename_prefix + name
		add(path[:-1] + (name,), (size, addr, att))

	cursor = [len(out)]

	def emit(blob: bytes) -> int:
		addr = ROM_BASE + cursor[0]
		out.extend(blob)
		out.extend(b"\0" * (-len(blob) & 3))
		cursor[0] = len(out)
		return addr

	def fold(name: str) -> bytes:
		return bytes(c + 32 if 65 <= c <= 90 else c for c in name.encode("utf-8"))

	def write_dir(node: dict) -> int:
		children = []
		for key, (name, value) in node.items():
			if isinstance(value, dict):
				children.append((name, True, (0, write_dir(value), KENTRY_ATT_DIR)))
			else:
				children.append((name, False, value))
		entries = bytearray()
		offsets = []
		for name, is_dir, (size, addr, att) in children:
			offsets.append((not is_dir, fold(name), len(entries) // 4))
			raw = struct.pack("<iIBB", size, addr, att, len(name)) + name.encode("utf-16le")
			entries += raw + b"\0" * (-len(raw) & 3)
		offsets.sort()
		subdirs = sum(1 for o in offsets if not o[0])
		sort_info = struct.pack("<HH", subdirs, len(offsets) - subdirs)
		sort_info += b"".join(struct.pack("<H", o[2]) for o in offsets)
		return emit(struct.pack("<i", len(entries)) + bytes(entries) + sort_info)

	def write_root_directory() -> None:
		variant = ours.u32(ours.header("iRomRootDirectoryList") + 4)
		put32(ROM_BASE + HDR["iRomRootDirectoryList"], emit(struct.pack("<iII", 1, variant, write_dir(tree))))

	boot = ours.data[:ours.header("iRomRootDirectoryList") - ours.base]
	if len(boot) > min(addr for _, _, size, addr, _ in donor_files if size) - ROM_BASE:
		raise SystemExit(f"our bootstrap ({len(boot):#x} bytes) overlaps the first donor file")
	out[0:len(boot)] = boot
	put32(ROM_BASE + HDR["iRomBase"], ROM_BASE)

	images = [(rom, addr) for rom, files in ((donor, kept), (ours, ours_files))
		for _, _, size, addr, _ in files if is_executable(rom, addr, size)]
	data_top = ours.header("iUserDataAddress")
	data_base = dll_data_base(images, data_top)
	if args.in_place:
		end = len(out)
		write_root_directory()
		base = ROM_BASE + ((end + 0xFFF) & ~0xFFF)
		extension, linked = link_in_place(bytes(out), sorted(args.in_place.iterdir()), base, data_base,
			Path(args.output).parent)
		first = min(addr for _, _, _, addr, _ in linked) - base
		# rombuild leaves the image header out of the size of an executable
		last = max(addr + IMG_HEADER_SIZE + size for _, _, size, addr, _ in linked) - base
		del out[end:]
		out += b"\xff" * (base - ROM_BASE + first - end) + extension.data[first:last]
		out += b"\0" * (-len(out) & 3)
		cursor[0] = len(out)
		for path, _, size, addr, att in linked:
			add(path, (size, addr, att))
			images.append((extension, addr))
		data_base = dll_data_base(images, data_top)

	write_root_directory()
	code_bases = []
	limit = 0
	for rom, addr in images:
		descriptor = rom.u32(addr + IMG_EXCEPTION_DESCRIPTOR)
		if descriptor and descriptor != 0xFFFFFFFF:
			code_bases.append(rom.u32(addr + IMG_CODE_ADDRESS))
			limit = max(limit, rom.u32(descriptor + EXCEPTION_DESCRIPTOR_RO_SEGMENT_LIMIT))
	code_bases.sort()
	exception_table = emit(struct.pack("<i", len(code_bases)) + b"".join(struct.pack("<I", c) for c in code_bases)
		+ struct.pack("<I", limit or 0xFFFFFFFF))

	packed = b""
	if args.rofs:
		with open(args.rofs, "rb") as source:
			volume = source.read()
		packed = rofs.pack(volume)
		print(f"ROFS: {len(volume)} bytes, {len(packed)} bytes with LZ4 and index")
	out += b"\xff" * (-(len(out) + len(packed)) & 0xFFF)
	out += packed
	total = len(out)
	put32(ROM_BASE + HDR["iRomSize"], total)
	put32(ROM_BASE + HDR["iCompressedSize"], total)
	put32(ROM_BASE + HDR["iUncompressedSize"], total)
	put32(ROM_BASE + HDR["iTotalUserDataSize"], (data_top - data_base + 0xFFF) & ~0xFFF)
	put32(ROM_BASE + HDR["iRomExceptionSearchTable"], exception_table)
	put32(ROM_BASE + HDR["iKernelLimit"], max(ours.header("iKernelLimit"), donor.header("iKernelLimit")))
	put32(ROM_BASE + HDR["iCheckSum"], 0)
	checksum = sum(struct.unpack_from(f"<{total // 4}I", out)) & 0xFFFFFFFF
	put32(ROM_BASE + HDR["iCheckSum"], (0x12345678 - checksum) & 0xFFFFFFFF)
	open(args.output, "wb").write(out)

	print(f"donor files kept {len(kept)}, dropped {len(dropped)} ({len(replaced)} replaced by ours); "
		f"our files {len(ours_files)}; references redirected {patched}; "
		f"donor imports {len(imports)}; size {total:#x}")
	if args.show_unknown:
		for path, values in sorted(unknown.items()):
			print(f"not an export: {path} -> {', '.join(sorted(values))}")


if __name__ == "__main__":
	main()
