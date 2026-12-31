"""Pack a read-only Symbian volume as independent LZ4 blocks for the ROFS media driver."""
import ctypes
import re
import struct

BLOCK_SIZE = 16 * 1024
BLOCK_ALIGNMENT = 4
HC_LEVEL = 12


def portrait_wsini(source: bytes) -> bytes:
	text = source.decode("utf-16")
	text = re.sub(r"(?m)^WINDOWMODE [^\r\n]*", "WINDOWMODE COLOR64K", text)
	text = re.sub(r"(?m)^(SCR_\w+2|S60_SCR_\w+2|S60_HWSTATE_\w+) .*\r?\n", "", text)
	return text.encode("utf-16")


def single_acm_port(settings: bytes) -> bytes:
	"""Leave the modem port and drop the vendor-specific one: the PC Suite mode with both of them needs seven IN endpoints,
	and the USB controller has five."""
	count = b"NumberOfAcmFunctions= 2"
	if settings.count(count) != 1:
		raise ValueError("expected two ACM functions")
	return settings.replace(count, b"NumberOfAcmFunctions= 1")


def directory_blocks(image: bytes) -> range:
	"""The blocks with the directory that the file system uses: that of the ROFx extension, if there is one."""
	extension, = struct.unpack_from("<I", image, 44)
	header = extension if image[extension:extension + 4] == b"ROFx" else 0
	tree, tree_size, files, files_size = struct.unpack_from("<4I", image, header + 8)
	return range(min(tree, files) // BLOCK_SIZE, (max(tree + tree_size, files + files_size) - 1) // BLOCK_SIZE + 1)


def pack(image: bytes) -> bytes:
	"""The blocks of the directory stay as they are, for the file system reads them in place."""
	if not 0 < len(image) <= 0x7FFFFFFF or len(image) % BLOCK_ALIGNMENT:
		raise ValueError("invalid ROFS volume size")
	try:
		lz4 = ctypes.CDLL("liblz4.so.1")
	except OSError as error:
		raise SystemExit(f"ROFS compression requires liblz4: {error}") from error
	compress = lz4.LZ4_compress_HC
	compress.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]
	compress.restype = ctypes.c_int
	buf = ctypes.create_string_buffer(BLOCK_SIZE)
	plain = directory_blocks(image)
	data = bytearray()
	offsets = [0]
	for pos in range(0, len(image), BLOCK_SIZE):
		block = image[pos:pos + BLOCK_SIZE]
		size = 0
		if pos // BLOCK_SIZE not in plain:
			size = compress(block, buf, len(block), len(block) - BLOCK_ALIGNMENT, HC_LEVEL)
		data.extend(buf[:size] + bytes(-size % BLOCK_ALIGNMENT) if size else block)
		offsets.append(len(data))
	data.extend(struct.pack(f"<{len(offsets)}I", *offsets))
	data.extend(struct.pack("<4sI", b"RFL4", len(image)))
	return bytes(data)
