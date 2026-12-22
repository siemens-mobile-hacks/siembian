"""E50 v07.36 audio adaptation for the Simba hybrid."""
import hashlib
from pathlib import Path
import struct
import subprocess

CORE_SHA256 = "4a4cfdac24be0b37690abda770b938242ff1ac56b858046eac9c89dd2837113b"
DRIVER = 0xF83B29D0
CODE = 0x3B2B00


def install(core, out, dropped, directory, hal_function):
	if hashlib.sha256(core).hexdigest() != CORE_SHA256:
		raise SystemExit("RM-170 audio requires the RM-170 v07.36 donor with the SIP startup and ADN write fixes")
	if DRIVER not in dropped or dropped[DRIVER][0][-1].lower() != "aamdaifdriver.ldd":
		raise SystemExit("RM-170 audio requires the Simba replacement for AAMdaifDriver.ldd")

	source = Path(__file__).with_suffix(".s")
	obj = directory / "native.o"
	elf = directory / "native.elf"
	binary = directory / "native.bin"
	defines = ["--defsym", f"HAL_FUNCTION={hal_function}"] if hal_function is not None else []
	subprocess.run(["arm-none-eabi-as", *defines, source, "-o", obj], check=True)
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

	def jump(offset, original, name):
		# ldr r3, [pc, #0] / bx r3 / Thumb address, followed by padding
		code = struct.pack("<HHI", 0x4b00, 0x4718, 0xF8000001 + symbols[name])
		patch(offset, original, code + bytes(len(bytes.fromhex(original)) - len(code)))

	jump(0xEF85BC, "8847 3f1a be42 25dd", "amr_record_buffer")
	if hal_function is None:
		return

	jump(0xB4FD88, "0028 02da 3800 00f0 3ee9", "pcm_rate")
	jump(0xB4FE9C, "0700 686a 0168 8a69", "pcm_request")
	jump(0xB4F7F4, "0068 0001 0009 00f0 68ec", "pcm_first_buffer")
	jump(0xB4F8B4, "0068 0001 0009 00f0 08ec", "pcm_next_buffer")
	# MMFAudioOutput calls MMFDevSound::Capabilities through this import.
	patch(0xB500A0, "cd77 21f8", struct.pack("<I", 0xF8000001 + symbols["pcm_capabilities"]))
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
	# DevSoundAudioOutput queries the device before opening the compressed stream.
	jump(0xEEA374, "16a8 00f0 3aea 0222", "mp3_capabilities")
	# User::AllocZL initializes the extra rate fields and MMF converter state.
	patch(0x363218, "3c20", bytes.fromhex("7020"))
	call(0x35F8B6, "216c 139a", "mp3_target")
	call(0x36327E, "a16b e26b", "mp3_format")
	call(0x3633FC, "00f0 e6f9", "mp3_decode")

	jump(0xEE5518, "f3b5 87b0 0400 0500", "mp3_seek")
	jump(0xEE558C, "0cc9 2a67 6b67 a060", "mp3_preroll")
	jump(0x21CD44, "af61 206f 01f0 d6e8", "cancel_mp3")
	call(0x3B3FC2, "fff7 e4fe", "stream_wait")

	call(0x3B43DA, "03f0 8afc", "mp3_drain")
