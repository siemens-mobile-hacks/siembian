"""Run a TextShell guest audio regression."""
from pathlib import Path
import math
import re
import struct
import subprocess
import sys
import time


def run_guest(directory, mode):
	result = {
		"click": "Key click", "script": "Audio script", "startup": "Mdaif startup",
		"isi": "ISI audio", "tails": "PCM tails", "underrun": "PCM underrun",
	}[mode]
	result += " regression result "
	serial = directory / "boot.log"
	serial.unlink(missing_ok=True)
	cmd = ["tools/run.sh", directory / "test.bin", serial, "--rw"]
	wav = directory / "test.wav"
	capture = mode in ("click", "tails", "underrun")
	if mode in ("click", "tails"):
		cmd.extend(["--trace-io", "PMIC"])
	if capture:
		cmd.extend(["--", "-audio", f"wav,path={wav},out.frequency=48000", "-monitor", "stdio"])
	with (directory / "emu.log").open("w") as log:
		process = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT)
		try:
			deadline = time.monotonic() + 90
			while process.poll() is None and time.monotonic() < deadline:
				if serial.exists():
					output = serial.read_text(errors="replace")
					if result in output or "FAULT:" in output:
						break
				time.sleep(0.1)
		finally:
			try:
				if capture:
					process.communicate(b"quit\n", timeout=10)
			finally:
				if process.poll() is None:
					process.terminate()
					process.wait(timeout=10)
	output = serial.read_text(errors="replace")
	if result + "0" not in output.splitlines() or "FAULT:" in output:
		raise RuntimeError(output[-1024:])
	print(next(line for line in output.splitlines() if "regression result" in line))
	if mode == "underrun":
		counts = re.findall(r"Mdaif: (\d+) writes, \d+ ticks, (\d+) silence blocks, close 0", output)
		if counts != [("85", "3"), ("24", "3")]:
			raise ValueError(f"Unexpected underrun counts: {counts}")
	if mode in ("click", "tails"):
		trace = (directory / "emu.log").read_text(errors="replace")
		mono = re.findall(r"WRITE\[1\] 42: (..)", trace)
	if mode == "tails":
		if mono != ["02", "00"] * 8:
			raise ValueError(f"Expected one speaker enable and disable per stream, got {mono}")
	elif mode == "click":
		triggers = [value for value in mono if int(value, 16) & 8]
		expected = ["08"] * 2
		if triggers != expected:
			raise ValueError(f"Unexpected PASIC click writes {triggers}")
		print(f"PASIC triggers {triggers}")
	if capture:
		check_capture(wav.read_bytes(), mode)


def check_capture(wav, mode):
	if (wav[:4] != b"RIFF" or wav[8:16] != b"WAVEfmt " or wav[36:40] != b"data"
			or struct.unpack_from("<HHIIHH", wav, 20) != (1, 2, 48000, 192000, 4, 16)):
		raise ValueError("Expected 48 kHz stereo S16LE capture")
	if mode == "tails":
		check_tails(wav)
	elif mode == "underrun":
		check_underrun(wav)
	else:
		check_click(wav)


def check_click(wav):
	samples = struct.unpack_from(f"<{(len(wav) - 44) // 2}h", wav, 44)
	# Seven cycles at 2881 Hz have thirteen internal edges. Third differences suppress PCM and DTMF.
	edges = [round(i * 48000 / (2 * 2881)) for i in range(1, 14)]
	for channel in range(2):
		side = samples[channel::2]
		diff = [d - 3 * c + 3 * b - a for a, b, c, d in zip(side, side[1:], side[2:], side[3:])]
		scores = [sum((-1 if j & 1 else 1) * diff[i + offset] for j, offset in enumerate(edges)) / len(edges)
			for i in range(len(diff) - edges[-1])]
		if not scores:
			raise ValueError("Truncated PASIC capture")
		peak = max(scores)
		index = scores.index(peak)
		start = index + 2
		if peak < 220 or any(v > 220 and abs(i - index) > 117 for i, v in enumerate(scores)):
			raise ValueError(f"Expected a single PASIC click on channel {channel}")
		for j, offset in enumerate(edges):
			if (-1 if j & 1 else 1) * diff[index + offset] < peak / 4:
				raise ValueError(f"Missing PASIC edge {j + 1} at frame {start + offset} on channel {channel}")
		if abs(start - 120) > 2:
			raise ValueError(f"Unexpected PASIC wakeup at frame {start} on channel {channel}")
		print(f"PASIC click at {start / 48:.2f} ms on channel {channel}, edge response {peak:.1f}")


def amplitude(samples, frequency):
	c = 2 * math.cos(2 * math.pi * frequency / 48000)
	x = y = 0
	for sample in samples:
		x, y = sample + c * x - y, x
	return 2 * math.sqrt(x * x + y * y - c * x * y) / len(samples)


def check_tails(wav):
	samples = struct.unpack_from(f"<{(len(wav) - 44) // 2}h", wav, 44)
	right = samples[1::2]
	cursor = 0
	initial = None
	for tail in (5, 10, 15):
		for padded in (False, True):
			start = next((i for i in range(cursor, len(right)) if abs(right[i]) > 10), None)
			if start is None:
				raise ValueError(f"Missing {tail} ms tail trial")
			end = 240 + tail
			levels = [amplitude(right[i:i + 48], 2000) for i in range(start, start + (end + 50) * 48, 48)]
			steady = levels[100]
			if initial is None:
				initial = steady
			if abs(steady - initial) > 0.05 * initial:
				raise ValueError(f"PCM gain changed after reopen from {initial:.1f} to {steady:.1f}")
			if steady < 10 or min(levels[1:end]) < 0.8 * steady:
				raise ValueError(f"Truncated PCM at frame {start}")
			if start + (end + 50) * 48 > len(right) or max(levels[end + 1:end + 50]) > 0.1 * steady:
				raise ValueError(f"Repeated PCM after frame {start + end * 48}")
			cursor = start + (end + 50) * 48
			print(f"{start / 48:.1f} ms: 240 + {tail} ms, explicit padding {padded}, 2 kHz amplitude {steady:.1f}")
	start = next((i for i in range(cursor, len(right)) if abs(samples[2 * i]) > 10), None)
	if start is None or start + 240 * 48 > len(right):
		raise ValueError("Missing PCM saturation trial")
	# The cancelled write carries 4 kHz on the left. PASIC mixes both sides into the loudspeaker.
	left = samples[:cursor * 2:2]
	if any(amplitude(left[i:i + 144], 4000) > 0.1 * initial for i in range(0, cursor - 144, 48)):
		raise ValueError("Cancelled left channel leaked after restart")
	if max(map(abs, right[cursor:start - 48]), default=0) > 10:
		raise ValueError("Unexpected PCM after the final tail")
	for channel, hz in enumerate((1000, 2000)):
		side = samples[start * 2 + channel::2]
		before = side[40 * 48:100 * 48]
		after = side[160 * 48:220 * 48]
		reference = amplitude(before, hz)
		overload = amplitude(after, hz)
		print(f"{hz} Hz: full scale {reference:.1f}, overload {overload:.1f}")
		error = math.sqrt(sum((a - b) ** 2 for a, b in zip(before, after)) / len(before))
		if reference < 10 or error > 0.02 * reference:
			raise ValueError(f"PCM overflow on channel {channel}")


def check_underrun(wav):
	samples = struct.unpack_from(f"<{(len(wav) - 44) // 2}h", wav, 44)
	for channel in range(2):
		side = samples[channel::2]
		def active(hz, begin, end):
			return [ms for ms in range(begin, end, 2) if amplitude(side[ms * 48:(ms + 2) * 48], hz) > 10]

		if len(side) < 3000 * 48:
			raise ValueError("Incomplete underrun capture")
		for hz, begin, end, duration in ((1000, 0, 500, 400), (2000, 500, 2000, 1280), (3000, 2000, 2200, 5)):
			levels = [amplitude(side[ms * 48:(ms + 1) * 48], hz) for ms in range(begin, end)]
			threshold = max(10, max(levels) / 2)
			pulse = [i for i, level in enumerate(levels) if level > threshold]
			if not pulse or abs(len(pulse) - duration) > 1 or pulse[-1] - pulse[0] + 1 != len(pulse):
				raise ValueError(f"Expected {duration} ms of uninterrupted {hz} Hz on channel {channel}")
		for begin, end in ((440, 600), (1970, 2070), (2150, 2210)):
			if max(map(abs, side[begin * 48:end * 48])) > 10:
				raise ValueError(f"PCM replay during gap at {begin} ms on channel {channel}")
		first = active(500, 2220, 2800)
		second = active(1000, 2800, len(side) // 48 - 1)
		if not 460 <= len(first) * 2 <= 500 or len(second) * 2 < 200 or second[0] - first[-1] < 100:
			raise ValueError(f"Receiver replay or dropout on channel {channel}")
		print(f"Channel {channel}: PCM0 and receiver recovered, isolated 5 ms write played once")


if __name__ == "__main__":
	run_guest(Path(sys.argv[1]), sys.argv[2])
