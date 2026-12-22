"""Exercise the RM-170 native mixer hooks in a linked SG2 image using Unicorn."""
import argparse
from pathlib import Path
import struct

from romlink import ROM_BASE, Rom, exports
from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm_const import (
	UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
	UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_SP,
)

STACK = 0x10fe00
RETURN = 0x10f000
SERVER = 0x100000
MIX48 = 0x100100
MIX44 = 0x100200
STREAM = 0x100300
FORMAT = 0x100400
MP3 = 0x33504d20
PCM16 = 0x36315020
BIND_ENGINE = 0xf83bf888
ADD_CLIENT = 0xf83b7d96


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("flash", type=Path)
	parser.add_argument("--amr-only", action="store_true", help="check recording with the original 48 kHz mixer")
	args = parser.parse_args()
	cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
	cpu.mem_map(0xf8000000, 0x4000000)
	with args.flash.open("rb") as flash:
		size = args.flash.stat().st_size
		if size == 0x4000000:
			flash.seek(0x80000)
		elif size != 0x3ec0000:
			parser.error("Expected a 64 MiB SG2 fullflash or an EL71 firmware slice")
		rom = Rom(flash.read(0x3680000), ROM_BASE)
		cpu.mem_write(ROM_BASE, rom.data)
	cpu.mem_map(0x100000, 0x10000)

	def put(address, value):
		cpu.mem_write(address, struct.pack("<I", value))

	def get(address):
		return struct.unpack("<I", cpu.mem_read(address, 4))[0]

	def run(start, end, r0, r1, r2):
		cpu.reg_write(UC_ARM_REG_R0, r0)
		cpu.reg_write(UC_ARM_REG_R1, r1)
		cpu.reg_write(UC_ARM_REG_R2, r2)
		cpu.reg_write(UC_ARM_REG_R3, 0)
		cpu.reg_write(UC_ARM_REG_SP, STACK)
		cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
		cpu.emu_start(start | 1, end, count=1000)
		assert cpu.reg_read(UC_ARM_REG_PC) == end
		assert cpu.reg_read(UC_ARM_REG_SP) == STACK
		return cpu.reg_read(UC_ARM_REG_R0)

	# AMR output must survive Stop immediately after a complete input packet.
	position = RETURN + 4
	cpu.mem_write(position, b"\x70\x47")  # bx lr
	put(STREAM + 44, FORMAT)
	for length, last, remaining, submit in (
		(14, 0, 1024, 14), (32, 0, 1024, 32), (14, 0, 14, 14),
		(14, 0, 8, 8), (14, 1, 1024, None), (0, 1, 1024, None),
	):
		put(FORMAT + 36, last)
		cpu.reg_write(UC_ARM_REG_R4, STREAM)
		cpu.reg_write(UC_ARM_REG_R6, length)
		cpu.reg_write(UC_ARM_REG_R7, 1024)
		end = 0xf8ef8610 if submit is None else 0xf8ef85c4
		run(0xf8ef85bc, end, 1024 - remaining, position | 1, 0)
		if submit is not None:
			assert cpu.reg_read(UC_ARM_REG_R7) == submit

	if args.amr_only:
		print("PASS RM-170 AMR packet delivery")
		return

	euser = next(addr for path, _, _, addr, _ in rom.files() if path[-1].lower() == "euser.dll")
	hal = exports(rom, euser)[1213 - 1] & ~1

	caps = FORMAT

	def capabilities(cpu, _address, _size, _data):
		assert cpu.reg_read(UC_ARM_REG_R0) == caps and cpu.reg_read(UC_ARM_REG_R1) == STREAM
		cpu.mem_write(caps, struct.pack("<4I", rates, 2, 3, 4096))
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	def speaker_rate(cpu, _address, _size, _data):
		assert cpu.reg_read(UC_ARM_REG_R0) == 6 and cpu.reg_read(UC_ARM_REG_R1) == 0x80
		assert cpu.reg_read(UC_ARM_REG_R2) == cpu.reg_read(UC_ARM_REG_R3) == 0
		cpu.reg_write(UC_ARM_REG_R0, hz)
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	cpu.hook_add(UC_HOOK_CODE, capabilities, begin=0xf82177cc, end=0xf82177cc)
	cpu.hook_add(UC_HOOK_CODE, speaker_rate, begin=hal, end=hal)
	for hz, rates, expected in ((44100, 0x67f, 0x2a), (44100, 0x60, 0x20),
			(48000, 0x67f, 0x67f), (0, 0x67f, 0x67f), (-5, 0x67f, 0x67f)):
		cpu.reg_write(UC_ARM_REG_R0, FORMAT)
		cpu.reg_write(UC_ARM_REG_R1, STREAM)
		cpu.reg_write(UC_ARM_REG_SP, STACK)
		cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
		cpu.emu_start(0xf8b5009c, RETURN, count=100)
		assert cpu.reg_read(UC_ARM_REG_PC) == RETURN and cpu.reg_read(UC_ARM_REG_SP) == STACK
		assert cpu.reg_read(UC_ARM_REG_R0) == FORMAT
		assert cpu.mem_read(FORMAT, 16) == struct.pack("<4I", expected, 2, 3, 4096)

	# Only stereo MP3 on a live native sink negotiates the lower device rate here.
	cpu.reg_write(UC_ARM_REG_R4, SERVER)
	caps = STACK + 88
	rates = 0x67f
	for hz, codec, source, channels, expected in (
		(44100, MP3, 48000, 2, 0x2a),
		(48000, MP3, 48000, 2, rates),
		(0, MP3, 48000, 2, rates),
		(44100, MP3, 44100, 2, rates),
		(44100, MP3, 48000, 1, rates),
		(44100, PCM16, 48000, 2, rates),
	):
		put(SERVER + 68, source)
		put(SERVER + 72, channels)
		put(SERVER + 76, codec)
		run(0xf8eea374, 0xf8eea37c, 0, STREAM, 0)
		assert get(caps) == expected

	# Only a live MP3 restarts. A paused player stays paused until Play.
	def controller(cpu, address, _size, _data):
		calls.append(address)
		assert cpu.reg_read(UC_ARM_REG_R0) == SERVER
		if address == 0xf8ee5520:
			sp = cpu.reg_read(UC_ARM_REG_SP)
			assert get(sp + 28) == SERVER and get(sp + 32) == FORMAT
			for i, reg in enumerate((UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7)):
				cpu.reg_write(reg, get(sp + 36 + i * 4))
			cpu.reg_write(UC_ARM_REG_SP, sp + 56)
			cpu.reg_write(UC_ARM_REG_PC, get(sp + 52))
		else:
			cpu.reg_write(UC_ARM_REG_R1, 0)
			cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	pause, seek, play = 0xf8ee53c4, 0xf8ee5520, 0xf8ee5210
	hooks = [cpu.hook_add(UC_HOOK_CODE, controller, begin=a, end=a) for a in (pause, seek, play)]
	for codec, state in ((MP3, 0), (MP3, 1), (MP3, 2), (MP3, 3), (MP3, 4), (PCM16, 2)):
		put(SERVER + 104, codec)
		put(SERVER + 180, state)
		calls = []
		run(0xf8ee5518, RETURN, SERVER, FORMAT, 0)
		assert calls == ([pause, seek, play] if codec == MP3 and state in (2, 3) else [seek])
	for hook in hooks:
		cpu.hook_del(hook)

	for codec, samples, offset, expected in (
		(MP3, 1152, 136256, 135745), (MP3, 1152, 400, 0),
		(MP3, 576, 720, 720), (PCM16, 1152, 136256, 136256),
	):
		put(SERVER + 104, codec)
		put(SERVER + 196, STREAM)
		put(STREAM + 20, samples)
		put(FORMAT, 17000000)
		put(FORMAT + 4, 1)
		cpu.reg_write(UC_ARM_REG_R4, SERVER + 192)
		cpu.reg_write(UC_ARM_REG_R5, SERVER)
		assert run(0xf8ee558c, 0xf8ee5594, offset, FORMAT, 0) == expected
		assert get(SERVER + 200) == expected
		assert get(SERVER + 112) == 17000000 and get(SERVER + 116) == 1

	def output(cpu, address, _size, _data):
		calls.append((address, cpu.reg_read(UC_ARM_REG_R0)))
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	suspend, stop = 0xf818fd6a, 0xf821def8
	hooks = [cpu.hook_add(UC_HOOK_CODE, output, begin=a, end=a) for a in (suspend, stop)]
	for codec, state in ((MP3, 1), (MP3, 2), (PCM16, 1)):
		calls = []
		put(SERVER + 112, FORMAT)
		put(SERVER + 836, codec)
		put(SERVER + 908, state)
		cpu.reg_write(UC_ARM_REG_R4, SERVER)
		cpu.reg_write(UC_ARM_REG_R5, SERVER + 896)
		cpu.reg_write(UC_ARM_REG_R7, 0)
		run(0xf821cd44, 0xf821cd4c, 0, 0, 0)
		expected = [(stop, FORMAT)]
		if codec == MP3 and state == 1:
			expected.insert(0, (suspend, SERVER + 812))
		assert calls == expected
	for hook in hooks:
		cpu.hook_del(hook)

	for codec in (PCM16, MP3):
		put(STACK + 44, STREAM)
		put(STREAM + 88, codec)
		put(SERVER + 72, MIX44)
		put(MIX44 + 48, 2)
		assert run(0xf83b3fc2, 0xf83b3fc6, SERVER, 0, 0) == (0 if codec == MP3 else 2)

	# Finish the last MP3 at a fixed output position, including counter wrap.
	eap_stop, written, origin = 0xf83b7cf2, 0xf83bafc0, 0xf83bafb8
	progress, after = 0xf83bace0, 0xf83bab28

	def drain(cpu, address, _size, _data):
		calls.append(address)
		arg = cpu.reg_read(UC_ARM_REG_R0)
		if address == eap_stop:
			assert arg == MIX44 and cpu.reg_read(UC_ARM_REG_R1) == 1
		elif address == written:
			cpu.reg_write(UC_ARM_REG_R0, 100)
		elif address == origin:
			cpu.reg_write(UC_ARM_REG_R0, initial)
		elif address == progress:
			assert arg == FORMAT and cpu.reg_read(UC_ARM_REG_R1) == 2
			cpu.reg_write(UC_ARM_REG_R0, next(positions))
		else:
			assert address == after and arg == 10000
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	hooks = [cpu.hook_add(UC_HOOK_CODE, drain, begin=a, end=a) for a in (eap_stop, written, origin, progress, after)]
	for codec, state, clients, initial, readings, waits in (
		(MP3, 1, 1, 2160, [2170, 2245, 2265], 2),
		(MP3, 1, 1, 0x7fffffe0, [0x7ffffff0, 0x80000044], 1),
		(MP3, 1, 1, 0xffffffc0, [0xfffffff0, 37], 1),
		(MP3, 1, 1, 0, [100], 0),
		(MP3, 1, 1, 0, [20] * 16, 16),
		(MP3, 3, 1, 0, [], 0),
		(MP3, 1, 2, 0, [], 0),
		(PCM16, 1, 1, 0, [], 0),
	):
		calls = []
		positions = iter(readings)
		put(SERVER + 72, MIX44)
		put(SERVER + 92, FORMAT)
		put(MIX44 + 48, clients)
		put(STREAM + 88, codec)
		put(STREAM + 120, state)
		cpu.reg_write(UC_ARM_REG_R4, SERVER)
		cpu.reg_write(UC_ARM_REG_R5, STREAM)
		run(0xf83b43da, 0xf83b43de, MIX44, 1, 0)
		assert cpu.reg_read(UC_ARM_REG_R4) == SERVER and cpu.reg_read(UC_ARM_REG_R5) == STREAM
		assert calls.count(after) == waits
		assert calls.count(progress) == len(readings)
		assert calls.count(written) == calls.count(origin) == int(bool(readings))
		assert calls[0] == eap_stop and calls.count(eap_stop) == 1
	for hook in hooks:
		cpu.hook_del(hook)

	# Feed complete stereo frames through the linked Nokia MMF converter.
	frame = 0x102000
	length = 0x101000

	def decode(cpu, _address, _size, _data):
		assert get(cpu.reg_read(UC_ARM_REG_SP)) == length
		assert cpu.reg_read(UC_ARM_REG_R3) == frame
		put(length, decoded)
		cpu.reg_write(UC_ARM_REG_R0, error)
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	hook = cpu.hook_add(UC_HOOK_CODE, decode, begin=0xf83637cc, end=0xf83637cc)
	put(STACK, length)
	put(SERVER + 64, STREAM)
	put(STREAM, 0xf836924c)
	put(STREAM + 112, 0xdeadbeef)
	put(frame - 4, 0xdeadbeef)
	put(frame + 4608, 0xdeadbeef)

	def decode_block(samples):
		cpu.mem_write(frame, samples)
		cpu.reg_write(UC_ARM_REG_R4, STREAM)
		cpu.reg_write(UC_ARM_REG_SP, STACK)
		cpu.reg_write(UC_ARM_REG_R3, frame)
		cpu.emu_start(0xf83633fd, 0xf8363400, count=30000)
		assert cpu.reg_read(UC_ARM_REG_PC) == 0xf8363400
		assert cpu.reg_read(UC_ARM_REG_SP) == STACK
		assert cpu.reg_read(UC_ARM_REG_R0) == (error & 0xffffffff)
		assert get(frame - 4) == get(frame + 4608) == get(STREAM + 112) == 0xdeadbeef
		return get(length)

	for source, target, channels in (
		(44100, 32, 2), (48000, 64, 2), (48000, 32, 2), (44100, 32, 2),
		(48000, 32, 2), (48000, 64, 2), (48000, 32, 2), (48000, 32, 1),
	):
		produced = 0
		for block in range(3):
			put(SERVER + 100, target)
			cpu.reg_write(UC_ARM_REG_R4, SERVER)
			run(0xf835f8b6, 0xf835f8ba, 0, 0, 0)
			put(FORMAT + 16, source)
			put(FORMAT + 56, channels)
			put(FORMAT + 60, 1152)
			cpu.reg_write(UC_ARM_REG_R4, FORMAT)
			cpu.reg_write(UC_ARM_REG_R5, STREAM)
			run(0xf836327e, 0xf8363282, 0, 0, 0)
			start = block * 1152
			samples = struct.pack("<1152I", *range(start, start + 1152))
			if block == 1:
				for decoded, error in ((0, 0), (4608, -20)):
					assert decode_block(samples) == decoded
					assert cpu.mem_read(frame, len(samples)) == samples
			decoded, error = 4608, 0
			size = decode_block(samples)
			if source == 48000 and target == 32 and channels == 2:
				assert size in (1058 * 4, 1059 * 4)
				step = (48000 << 16) // 44100
				for i in range(size // 4):
					expected = ((produced + i) * step) >> 16
					assert get(frame + i * 4) == expected, (source, target, block, i, expected, get(frame + i * 4))
				produced += size // 4
			else:
				assert size == 4608 and cpu.mem_read(frame, size) == samples
	cpu.hook_del(hook)

	leave = 0xf8b5000c
	allocate = 0xf8b500cc
	cpu.reg_write(UC_ARM_REG_R4, STREAM)
	cpu.reg_write(UC_ARM_REG_R7, -5)
	for source, mask, channels, output_channels, target in (
		(8000, 0x2a, 1, 1, 11025), (8000, 0x2a, 2, 2, 11025),
		(8000, 0x2a, 1, 2, 0), (8000, 0x2a, 2, 1, 0),
		(8000, 0x20, 1, 1, 0), (6000, 0x2a, 1, 1, 0),
	):
		put(STACK + 100, mask)
		put(STREAM + 76, source)
		put(STREAM + 80, channels)
		put(STREAM + 104, output_channels)
		put(STREAM + 116, 0)
		result = run(0xf8b4fd88, 0xf8b4fd92 if target else leave, -1, 0, 0)
		if target:
			assert get(STREAM + 96) == 2 and get(STREAM + 116) == target
		else:
			assert result == 0xfffffffb
			assert cpu.reg_read(UC_ARM_REG_LR) == 0xf8b4fd93

	put(STREAM + 36, SERVER)
	put(SERVER, SERVER + 4)
	put(SERVER + 28, RETURN | 1)
	cpu.reg_write(UC_ARM_REG_R5, STREAM)
	for source, target, size, request in (
		(8000, 11025, 2048, 1024), (8000, 11025, 2047, 1020),
		(48000, 44100, 2048, 2048),
	):
		put(STREAM + 76, source)
		put(STREAM + 112, 1)
		put(STREAM + 116, target)
		put(FORMAT + 32, size)
		cpu.reg_write(UC_ARM_REG_SP, STACK)
		cpu.reg_write(UC_ARM_REG_R0, 42)
		cpu.reg_write(UC_ARM_REG_R6, FORMAT)
		cpu.emu_start(0xf8b4fe9d, RETURN, count=100)
		assert cpu.reg_read(UC_ARM_REG_PC) == RETURN
		assert cpu.reg_read(UC_ARM_REG_LR) == 0xf8b4fea9
		assert cpu.reg_read(UC_ARM_REG_R7) == 42
		assert cpu.reg_read(UC_ARM_REG_R1) == FORMAT and get(FORMAT + 32) == request

		for entry, resume in ((0xf8b4f7f4, 0xf8b4f7ff), (0xf8b4f8b4, 0xf8b4f8bf)):
			put(FORMAT, 0x20000000 | request)
			put(FORMAT + 4, size)
			expected = request * 2 if source == 8000 else request
			assert run(entry, allocate, FORMAT, 0, 0) == expected
			assert cpu.reg_read(UC_ARM_REG_LR) == resume
			if source == 8000:
				put(FORMAT + 4, expected - 1)
				assert run(entry, leave, FORMAT, 0, 0) == 0xfffffff7

	for rate, kind, direction, slot in (
		(32, 0, 1, 6), (64, 0, 1, 6), (32, 3, 1, 0), (64, 3, 1, 0),
		(64, 0, 2, 1), (1, 0, 1, 2), (1, 0, 2, 3), (32, 0, 2, 6),
	):
		cpu.mem_write(STACK, struct.pack("<7I", 0, 0, 0, kind, direction, 0, 0))
		assert run(0xf83b0aba, RETURN, 0, rate, 2) == slot, (rate, kind, direction)

	slot = 0x100500
	put(slot + 52, 1)
	for rate, target in ((16, 0xf8406d3a), (32, 0xf83b15d6)):
		cpu.mem_write(FORMAT, struct.pack("<10I", rate, 2, 0, 0, 0, 0, 3, 1, 0, 0))
		cpu.reg_write(UC_ARM_REG_R0, slot)
		cpu.reg_write(UC_ARM_REG_R1, FORMAT)
		cpu.reg_write(UC_ARM_REG_SP, STACK)
		cpu.emu_start(0xf83b15b5, target, count=1000)
		assert cpu.reg_read(UC_ARM_REG_PC) == target
		assert get(slot + 52) == int(rate == 16), f"Incorrect slot ownership after rate {rate}"
	assert get(slot + 12) == 32

	factory = 0x100600
	observer = 0x100700
	put(factory + 8, slot)
	put(observer, observer + 4)
	put(observer + 4, RETURN | 1)
	cpu.reg_write(UC_ARM_REG_R4, factory)
	cpu.reg_write(UC_ARM_REG_R5, factory)
	cpu.reg_write(UC_ARM_REG_R7, slot)
	put(factory + 32, observer)
	run(0xf83b0df0, RETURN, 0, 0, 0)
	assert cpu.reg_read(UC_ARM_REG_R1) == 0xffffffee

	put(factory + 32, 0)
	put(slot + 76, 5)
	run(0xf83b0df0, 0xf83b0e22, 0, 0, 0)
	assert get(slot + 76) == 1
	wait = 0xf83b09a8
	cpu.hook_add(UC_HOOK_CODE, lambda cpu, *_: cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR)),
		begin=wait, end=wait)
	run(0xf83b0c6c, 0xf83b1e70, factory, 0, 0)
	assert cpu.reg_read(UC_ARM_REG_R0) == 0xffffffee and get(slot + 52) == 1
	put(slot + 76, 2)
	put(slot + 52, 0)
	run(0xf83b0c6c, 0xf83b0c70, factory, 0, 0)
	assert get(slot + 52) == 0

	def bind_engine(cpu, _address, _size, _data):
		bindings.append((cpu.reg_read(UC_ARM_REG_R0), cpu.reg_read(UC_ARM_REG_R1)))
		cpu.reg_write(UC_ARM_REG_R0, error)
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	cpu.hook_add(UC_HOOK_CODE, bind_engine, begin=BIND_ENGINE, end=BIND_ENGINE)
	cpu.hook_add(UC_HOOK_CODE, lambda cpu, *_: cpu.emu_stop(), begin=ADD_CLIENT, end=ADD_CLIENT)
	# Construct the pair through the patched call sites, including partial cleanup.
	put(SERVER + 72, 0)
	destroyed = []

	def destroy(cpu, _address, _size, _data):
		destroyed.append(cpu.reg_read(UC_ARM_REG_R0))
		cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

	hook = cpu.hook_add(UC_HOOK_CODE, destroy, begin=RETURN, end=RETURN)
	cpu.reg_write(UC_ARM_REG_R4, SERVER)
	for mixer, rate, hz, resume in ((MIX48, 64, 48000, 0xf83b3800), (MIX44, 32, 44100, 0xf83b3808)):
		put(mixer + 84, 0xdeadbeef)
		run(0xf83b77cc, 0xf83b7764, mixer, SERVER, 0)
		assert get(mixer + 84) == 0 and get(mixer + 92) == rate
		assert cpu.mem_read(mixer + 88, 4) == struct.pack("<f", hz)
		put(mixer, FORMAT)
		put(FORMAT + 4, RETURN | 1)
		put(mixer + 12, mixer + 128)
		put(mixer + 60, SERVER)
		run(0xf83b3804, resume, mixer, 0, 0)
		assert get(SERVER + 72) == MIX48
		if mixer == MIX48:
			assert cpu.reg_read(UC_ARM_REG_R0) == SERVER
			run(0xf83b3990, 0xf83b3996, MIX48, 0, 0)
			assert destroyed == [MIX48]
	assert get(SERVER + 76) == MIX48
	assert get(MIX48 + 84) == MIX44 and get(MIX44 + 84) == MIX48
	for current, peer in ((MIX48, MIX44), (MIX44, MIX48)):
		destroyed.clear()
		run(0xf83b3990, 0xf83b3996, current, 0, 0)
		assert destroyed == [peer, current]
	cpu.hook_del(hook)
	put(STACK + 24, STREAM)
	for current, rate, channels, codec, clients, users, expected in (
		(MIX48, 32, 2, MP3, 0, 0, MIX44),
		(MIX44, 64, 2, MP3, 0, 0, MIX48),
		(MIX48, 32, 2, MP3, 1, 0, MIX48),
		(MIX44, 64, 2, MP3, 1, 0, MIX44),
		(MIX48, 32, 2, MP3, 0, 1, MIX48),
		(MIX48, 32, 1, MP3, 0, 0, MIX48),
		(MIX44, 32, 2, PCM16, 0, 0, MIX48),
	):
		bindings = []
		put(STACK + 28, 0)
		put(STREAM + 88, codec)
		put(current + 48, clients)
		put(current + 40, users)
		put(FORMAT, rate)
		put(FORMAT + 4, channels)
		put(SERVER + 72, current)
		put(SERVER + 76, current)
		result = run(0xf83b3be6, ADD_CLIENT, current, FORMAT, 5)
		assert not bindings
		assert get(SERVER + 72) == get(SERVER + 76) == current
		assert result == expected and cpu.reg_read(UC_ARM_REG_LR) == 0xf83b3beb
		assert cpu.reg_read(UC_ARM_REG_R1) == FORMAT and cpu.reg_read(UC_ARM_REG_R2) == 5

		put(STACK + 52, result)
		put(STACK + 68, 0xf83b7985)
		cpu.reg_write(UC_ARM_REG_R4, SERVER)
		run(0xf83b4156, 0xf83b415a, 0, 0, 0)
		assert cpu.reg_read(UC_ARM_REG_R1) == (32 if expected == MIX44 else 64)
		put(STACK + 68, RETURN | 1)
		run(0xf83b4156, 0xf83b415a, 0, 0, 0)
		assert cpu.reg_read(UC_ARM_REG_R1) == (32 if current == MIX44 else 64)

	connect = 0xf83b79ac
	retry = 0xf83b7970
	release = 0xf83b7a38
	close = 0xf83b7a2e
	for requested, failed, error, target in (
		(MIX44, False, 0, connect),
		(MIX48, False, 0, connect),
		(MIX44, True, 0, retry),
		(MIX48, True, 0, release),
		(MIX44, False, -15, close),
		(MIX48, False, -15, close),
	):
		bindings = []
		current = get(requested + 84)
		if target == retry:
			put(current + 52, 0xdeadbeef)
			put(current + 56, 0xdeadbeef)
		put(STACK + 32, int(failed))
		put(SERVER + 72, current)
		put(SERVER + 76, current)
		put(current + 48, 0)
		put(requested + 48, 1)
		cpu.reg_write(UC_ARM_REG_R4, requested)
		run(0xf83b79a6, target, 0, 0, 0)
		assert bindings == ([] if failed else [(requested + 16, requested + 128)])
		assert get(SERVER + 72) == get(SERVER + 76) == (requested if target == connect else current)
		assert get(requested + 48) == int(target == connect)
		assert get(current + 48) == int(target == retry)
		if target == retry:
			assert cpu.reg_read(UC_ARM_REG_R4) == MIX48
			assert get(STACK + 88) == MIX48 + 16
			assert get(STACK + 100) == MIX48 + 56
			assert get(STACK + 104) == MIX48 + 52
			assert get(MIX48 + 52) == get(MIX48 + 56) == 0
			run(0xf83b79a6, release, 0, 0, 0)
			assert not bindings and get(MIX48 + 48) == get(MIX44 + 48) == 0
	print("PASS RM-170 AMR packet delivery, MMF rates, MP3 seek, drain, frame continuity and buffers, slots, mixer switching, active clients, IPC failure and open fallback")


if __name__ == "__main__":
	main()
