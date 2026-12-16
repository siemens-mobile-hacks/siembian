"""Experimental E50 v07.36 stereo MP3 mixer selection for the Simba hybrid."""
import hashlib
from pathlib import Path
import struct
import subprocess

CORE_SHA256 = "084927b97f08680560fef805abfe8e1ee47bc6593d6c7212934ea2f000ea884f"
DRIVER = 0xF83B29D0
CODE = 0x3B2B00


def install(core, out, dropped, directory):
	if hashlib.sha256(core).hexdigest() != CORE_SHA256:
		raise SystemExit("native playback requires the RM-170 v07.36 donor with the SIP startup fix")
	if DRIVER not in dropped or dropped[DRIVER][0][-1].lower() != "aamdaifdriver.ldd":
		raise SystemExit("native playback requires the Simba replacement for AAMdaifDriver.ldd")

	source = Path(__file__).with_suffix(".s")
	obj = directory / "native.o"
	elf = directory / "native.elf"
	binary = directory / "native.bin"
	subprocess.run(["arm-none-eabi-as", source, "-o", obj], check=True)
	subprocess.run(["arm-none-eabi-ld", "-Ttext", hex(0xF8000000 + CODE), "-e", "0", "-o", elf, obj], check=True)
	subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", "-j", ".text", elf, binary], check=True)
	symbols = {}
	for line in subprocess.check_output(["arm-none-eabi-nm", "-g", obj], text=True).splitlines():
		offset, kind, name = line.split()
		if kind == "T":
			symbols[name] = CODE + int(offset, 16)

	blob = binary.read_bytes()
	if CODE + len(blob) > DRIVER - 0xF8000000 + dropped[DRIVER][2]:
		raise SystemExit("native playback code exceeds the discarded driver")
	out[CODE:CODE + len(blob)] = blob

	def patch(offset, original, replacement):
		before = bytes.fromhex(original)
		if len(before) != len(replacement) or out[offset:offset + len(before)] != before:
			raise SystemExit(f"unexpected RM-170 instructions at {offset:#x}")
		out[offset:offset + len(before)] = replacement

	def call(offset, original, name):
		delta = (symbols[name] - offset - 4) // 2
		if not -(1 << 21) <= delta < (1 << 21):
			raise SystemExit(f"Thumb call to {name} out of range")
		patch(offset, original, struct.pack("<HH", 0xf000 | ((delta >> 11) & 2047), 0xf800 | (delta & 2047)))

	# A rejected start can arrive before an error observer is registered.
	# Wake the waiting factory in the stopped state and release the slot before leaving.
	call(0x3B0DF0, "286a 0168", "start_error")
	call(0x3B0C6C, "fff7 9cfe", "wait_open")
	call(0x3B77CC, "fff7 caff", "init_mixer")
	call(0x3B3804, "a064 e064", "add_mixer")
	call(0x3B3990, "0168 4968", "close_peer")
	call(0x3B3BE6, "04f0 d6f8", "select_rate")
	call(0x3B79A6, "0898 0028", "open_result")
	call(0x3B4156, "4021 03a8", "common_rate")
	call(0x3B0AC6, "4028 0bd1", "check_slot")
	call(0x406CCC, "4028 34d1", "check_rate")
	# Validate and copy the format before claiming the slot. A leave skips the claim.
	patch(0x3B15C8, "2000 00f0 0aec 3900 2000 00f0 eaeb", bytes.fromhex("3900 2000 00f0 eceb 2000 00f0 06ec"))
	patch(0x3B77C4, "5420", bytes.fromhex("6020"))  # movs r0, #96
	patch(0x3B76E8, "2f4d", bytes.fromhex("a56d"))  # ldr r5, [r4, #88]
	patch(0x3B75D4, "7448", bytes.fromhex("a86d"))  # ldr r0, [r5, #88]
	patch(0x3BE134, "002a 03d1", bytes.fromhex("8a42 03d0"))  # cmp r2, r1 / beq return
