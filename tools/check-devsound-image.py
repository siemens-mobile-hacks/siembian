"""Verify the linked DevSound, MP3 and AMR components in an RM-170 hybrid ROM image."""
from pathlib import Path
import struct
import sys

from romlink import ROM_BASE, Rom, exports

rom = Rom(Path(sys.argv[1]).read_bytes(), ROM_BASE)
files = list(rom.files())
worker, = [addr for path, _, _, addr, _ in files if path[-1].lower() == "simbaplayback.exe"]
# TRomImageHeader::iS, MultimediaDD | CommDD | ProtServ.
sid, vendor, capabilities = struct.unpack_from("<IIQ", rom.data, worker - ROM_BASE + 0x44)
if (sid, vendor, capabilities) != (0x7f887603, 0x70000001, 0x10a):
	raise ValueError("Unexpected playback worker identity or capabilities")
server, = [addr for path, _, _, addr, _ in files if path[-1].lower() == "mmfdevsoundserver.dll"]
slots = exports(rom, server)
if rom.u32(server + 8) != 0x101f4582 or len(slots) != 4:
	raise ValueError("Unexpected DevSound UID or export count")
# E50 RM-170 v07.36 MMFAudioServer.exe StartThread import.
entry = rom.u32(0xf8222ae0)
if entry != slots[0] or entry == 0xf82196c1:
	raise ValueError(f"Incorrect DevSound thread entry {entry:#x}")

plugin, = [addr for path, _, _, addr, _ in files if path[-1].lower() == "mp3audioplaycontrollerplugin.dll"]
backend, = [addr for path, _, _, addr, _ in files if path[-1].lower() == "nokiamp3controller.dll"]
for image in (plugin, backend):
	if rom.u32(image + 8) != 0x101fafb6 or len(exports(rom, image)) != 1 or not exports(rom, image)[0]:
		raise ValueError("Unexpected MP3 controller UID or factory")
if backend != 0xf8ef1c60 or plugin == backend or exports(rom, plugin) == exports(rom, backend):
	raise ValueError("Expected distinct Simba and Nokia MP3 factories")
if rom.u32(0xf8ee5518) != 0xb087b5f3 or rom.u32(0xf8ee551c) != 0x00050004:
	raise ValueError("Unexpected MP3 seek adaptation")

device, = [addr for path, _, _, addr, _ in files if path[-1].lower() == "devsoundaudioinput.dll"]
input_slots = exports(rom, device)
if rom.u32(device + 8) != 0x101fafae or len(input_slots) != 11 or not input_slots[10]:
	raise ValueError("Missing recording input factory")
for controller, slot in (("AMR", 0xf8ef8cb4), ("3GP", 0xf8ef1260)):
	if rom.u32(slot) != input_slots[10]:
		raise ValueError(f"{controller} controller did not import the recording input")
if rom.u32(0xf8ef85bc) != 0x1a3f4788 or rom.u32(0xf8ef85c0) != 0xdd2542be:
	raise ValueError("Unexpected AMR controller adaptation")

print("Verified DevSound imports, playback worker security, MP3 and AMR controllers")
