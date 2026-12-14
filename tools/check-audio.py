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
		"click": "Key click", "script": "Audio script", "startup": "Mdaif startup", "mixer": "Mdaif startup", "rates": "PCM rate",
		"isi": "ISI audio", "tails": "PCM tails", "underrun": "PCM underrun",
	}[mode]
	result += " regression result "
	serial = directory / "boot.log"
	serial.unlink(missing_ok=True)
	cmd = ["tools/run.sh", directory / "test.bin", serial, "--rw"]
	wav = directory / "test.wav"
	capture = mode in ("click", "tails", "underrun", "rates", "mixer")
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
		if counts != [("85", "3"), ("84", "2"), ("24", "3")]:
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
	elif mode == "mixer":
		check_mixer(wav)
	elif mode == "rates":
		check_rates(wav)
	elif mode == "underrun":
		check_underrun(wav)
	else:
		check_click(wav)


def speaker_samples(wav):
	stereo = struct.unpack_from(f"<{(len(wav) - 44) // 2}h", wav, 44)
	return [(a + b) / 2 for a, b in zip(stereo[::2], stereo[1::2])]


def check_mixer(wav):
	side = speaker_samples(wav)
	states = []
	for ms in range(0, len(side) // 48 - 20, 10):
		block = side[ms * 48:(ms + 20) * 48]
		primary = amplitude(block, 1000) > 500
		secondary = amplitude(block, 3000) > 500
		states.append("M" if primary and secondary else "0" if primary else "1" if secondary else "-")
	# Both inputs, PCM1 alone, both inputs, PCM0 alone.
	sequence = "".join(states).rstrip("-")
	if not re.search(r"M{19,25}1{40,47}M{19,25}0{37,47}$", sequence):
		raise ValueError(f"Unexpected mixer sequence {sequence[-145:]}")
	print("Both mixer removal orders preserved the remaining input")


def check_rates(wav):
	side = speaker_samples(wav)
	# A 20-frame difference cancels both 2400 and 4800 Hz in the mono speaker mix.
	voice = [side[i] - side[i - 20] for i in range(4500 * 48, len(side))]
	edges = [i for i in range(1, len(voice)) if voice[i - 1] < 0 <= voice[i] and max(voice[i:i + 30]) > 100]
	cycles = [a for a, b in zip(edges, edges[1:]) if 35 < b - a < 90]
	if len(cycles) != 1600 or abs(cycles[-1] - cycles[0] - 1599 * 60) > 60:
		raise ValueError(f"PCM1 rendered {len(cycles)} of 1600 cycles at 800 Hz")
	print("PCM1 rendered 1600 cycles at 800 Hz before reopening at 48 kHz")

	for hz, begin, end in [
		(2205, 100, 1400), (1102.5, 500, 2050), (2205, 1950, 2380),
		(2400, 2600, 3750), (4800, 2900, 4380), (2400, 4280, 6870), (800, 4800, 6550),
	]:
		# Round a common period of both carriers to output frames to separate the inputs.
		frames = 87 if hz in (2205, 1102.5) else 60
		for i in range(begin * 48, end * 48, 12):
			if amplitude(side[i:i + frames], hz) < 30:
				raise ValueError(f"{hz} Hz dropout at {i / 48} ms")

	window = [1 - math.cos(2 * math.pi * i / 4800) for i in range(4800)]
	reference = {}
	for start, left, right, attenuated in [
		(100, 2205, 0, None), (500, 2205, 1102.5, None), (900, 2205, 1102.5, 1),
		(1260, 2205, 1102.5, 0), (1600, 0, 1102.5, None), (1950, 2205, 1102.5, None),
		(2280, 2205, 0, None), (2600, 2400, 0, None), (2900, 2400, 4800, None),
		(3300, 2400, 4800, 1), (3650, 2400, 4800, 0), (3970, 0, 4800, None),
		(4280, 2400, 4800, None), (4490, 2400, 0, None), (4800, 2400, 800, None),
		(5200, 2400, 800, 1), (5550, 2400, 800, None), (5900, 2400, 800, 0),
		(6450, 2400, 800, None), (6770, 2400, 4800, None),
	]:
		block = side[start * 48:(start + 100) * 48]
		if len(block) != 4800:
			raise ValueError("Truncated rate capture")
		samples = [v * w for v, w in zip(block, window)]
		for channel, hz in enumerate((left, right)):
			if not hz:
				inactive = (2205, 1102.5) if start < 2500 else (2400, 4800)
				if amplitude(samples, inactive[channel]) > 3:
					raise ValueError(f"Inactive input {channel} is audible at {start} ms")
				continue
			level = amplitude(samples, hz)
			if level < 30:
				raise ValueError(f"Missing {hz} Hz at {start} ms")
			ratio = level / reference.setdefault(hz, level)
			if channel == attenuated:
				if not 0.45 < ratio < 0.55:
					raise ValueError(f"Expected attenuation at {start} ms on channel {channel}, ratio {ratio:.3f}")
			elif abs(ratio - 1) > 0.05:
				raise ValueError(f"PCM gain changed at {start} ms on channel {channel}")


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
	end = (len(wav) - 44) // 192
	if end < 3000:
		raise ValueError("Incomplete underrun capture")
	for channel in range(2):
		def level(ms, hz):
			samples = struct.unpack_from("<192h", wav, 44 + ms * 192)
			return amplitude(samples[channel::2], hz)

		for old, new, stop, resume, finish in [(1000, 2000, 410, 655, 1900), (3000, 4000, 1210, 1400, 1850)]:
			for ms in range(60, finish, 2):
				before = level(ms, old)
				after = level(ms, new)
				if ms < stop - 10 and before < 10:
					raise ValueError(f"Lost {old} Hz at {ms} ms on channel {channel}")
				if stop + 20 <= ms < resume - 30 and max(before, after) > 10:
					raise ValueError(f"PCM replay during gap at {ms} ms on channel {channel}")
				if ms >= resume + 20 and (after < 10 or before > after / 5):
					raise ValueError(f"Interrupted {new} Hz recovery at {ms} ms on channel {channel}")

		pulse = [ms for ms in range(2000, 2220) if level(ms, 3000) > 10]
		if not 4 <= len(pulse) <= 8 or pulse[-1] - pulse[0] + 1 != len(pulse):
			raise ValueError(f"Missing or repeated isolated 5 ms write on channel {channel}: {pulse}")

		mono = []
		for ms in range(2240, end - 4, 4):
			old = level(ms, 500)
			new = level(ms, 1000)
			mono.append("a" if old > max(10, new) else "b" if new > 10 else "-")
		if not re.fullmatch(r"-*a{75,125}-{25,70}b{40,}", "".join(mono)):
			raise ValueError(f"Receiver replay or dropout on channel {channel}: {''.join(mono)}")
		print(f"Channel {channel}: continuous peer, both PCM streams recovered, isolated 5 ms write, receiver recovered")


if __name__ == "__main__":
	run_guest(Path(sys.argv[1]), sys.argv[2])
