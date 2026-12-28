"""Pack a read-only Symbian volume as independent LZ4 blocks for the ROFS media driver."""
import ctypes
import re
import struct

BLOCK_SIZE = 16 * 1024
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


def drop_dm_over_usb(spi: bytes) -> bytes:
	"""Keep the OBEX service of the device management (SyncML DM) off the USB: with it the PC Suite mode needs six
	IN endpoints, and the USB controller has five."""
	name = b"nsmlobexdmplugin"
	usb = b"OBEX/USB||"
	other_transports = b"OBEX/BT||OBEX/IrDA"
	service_size = 89
	unpacked_size_field = 17
	start = spi.index(name) - 8
	name_size, size = struct.unpack_from("<II", spi, start)
	end = start + 8 + name_size + size
	resource = spi[end - size:end]

	def text(transports):
		"""The run of literal text with two counted strings: the transports and the description of the service."""
		return bytes([len(transports) + service_size + 2, len(transports)]) + transports + bytes([service_size])

	unpacked_size, = struct.unpack_from("<H", resource, unpacked_size_field)
	resource_end, = struct.unpack_from("<H", resource, size - 2)
	if name_size != len(name) or resource_end != size - 4 or resource.count(text(usb + other_transports)) != 1:
		raise ValueError("unexpected SyncML DM registration")
	resource = bytearray(resource.replace(text(usb + other_transports), text(other_transports)))
	struct.pack_into("<H", resource, unpacked_size_field, unpacked_size - len(usb))
	struct.pack_into("<H", resource, len(resource) - 2, resource_end - len(usb))

	entry = struct.pack("<II", name_size, len(resource)) + name + resource
	next_entry = end + -end % 4
	return spi[:start] + entry + bytes(-len(entry) % 4) + spi[next_entry:]


def route_midi(spi: bytes) -> bytes:
	"""Register both MMF interfaces in the original Beatnik MIDI resource slot."""
	def implementation(uid, name, media, following):
		opaque = b"<s>Simba<i>" + media
		literal = b"\x01?" + bytes([len(opaque)]) + opaque
		return (struct.pack("<IBBB", uid, 1, len(name), len(name)) + name +
			bytes([len(literal) + following]) + literal)

	original = struct.pack("<HI", 1, 0x10202702) + b"\x01\x36\x36Beatnik MIDI controller"
	if spi.count(original) != 1:
		raise ValueError("expected one Beatnik MIDI registration")
	start = spi.index(original)
	end = spi.index(b"<s>Beatnik<i>0x101F7D02", start) + len(b"<s>Beatnik<i>0x101F7D02")
	# The literal run following the first Unicode name includes the next UID, version and character count.
	entries = (struct.pack("<H", 2) +
		implementation(0x10202702, b"Simba MIDI", b"0x101F7D02", 6) +
		implementation(0xE0008876, b"Simba playback", b"0x101F5D07", 0))
	if len(entries) != end - start:
		raise ValueError("unexpected MIDI registration size")
	spi = spi[:start] + entries + spi[end:]
	formats = spi.index(b"BAEMmfStructuredFormat")
	owners = b"0x10202702||0x101f8b24"
	for mime in (b"<m>audio/midi", b"<m>audio/sp-midi"):
		pos = spi.index(mime, formats)
		owner = spi.rindex(owners, formats, pos)
		length = owner + len(owners)
		if length + 1 + spi[length] != pos + len(mime) or b"<e>.mid<h>MThd" not in spi[length + 1:pos]:
			raise ValueError("unexpected MIDI format registration")
		spi = spi[:owner] + b"0x10202702||0xe0008876" + spi[length:]
	return spi


def pack(image: bytes) -> bytes:
	if not 0 < len(image) <= 0x7FFFFFFF:
		raise ValueError("invalid ROFS volume size")
	try:
		lz4 = ctypes.CDLL("liblz4.so.1")
	except OSError as error:
		raise SystemExit(f"ROFS compression requires liblz4: {error}") from error
	compress = lz4.LZ4_compress_HC
	compress.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]
	compress.restype = ctypes.c_int
	buf = ctypes.create_string_buffer(BLOCK_SIZE)
	data = bytearray()
	offsets = [0]
	for pos in range(0, len(image), BLOCK_SIZE):
		block = image[pos:pos + BLOCK_SIZE]
		size = compress(block, buf, len(block), len(block) - 1, HC_LEVEL)
		data.extend(buf[:size] if size else block)
		offsets.append(len(data))
	data.extend(struct.pack(f"<{len(offsets)}I", *offsets))
	data.extend(struct.pack("<4sI", b"RFL4", len(image)))
	return bytes(data)
