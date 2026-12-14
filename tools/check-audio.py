"""Run a TextShell guest audio regression."""
from pathlib import Path
import cmath
import math
import re
import struct
import subprocess
import sys
import time


def run_guest(directory, mode):
	result = {
		"mmf": "MMF MIDI", "smf": "Audio MIDI",
		"bank": "MIDI playback", "player": "MIDI client", "irq": "Audio IRQ", "recovery": "MIDI recovery", "shared": "MIDI shared",
		"click": "Key click", "script": "Audio script", "startup": "Mdaif startup", "mixer": "Mdaif startup", "rates": "PCM rate",
		"oscillators": "DSP oscillator", "isi": "ISI audio", "tails": "PCM tails", "underrun": "PCM underrun",
	}[mode]
	result += " regression result "
	serial = directory / "boot.log"
	serial.unlink(missing_ok=True)
	cmd = ["tools/run.sh", directory / "test.bin", serial, "--rw"]
	wav = directory / "test.wav"
	capture = mode in ("mmf", "smf", "bank", "player", "irq", "shared", "click", "tails", "underrun", "rates", "mixer", "isi", "oscillators")
	if mode in ("click", "isi", "mixer", "tails"):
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
					if "regression result" in output or "FAULT:" in output:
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
	results = [line for line in output.splitlines() if "regression result" in line]
	if results != [result + "0"] or "FAULT:" in output:
		raise RuntimeError(output[-1024:])
	print(results[0])
	if mode == "underrun":
		counts = re.findall(r"Mdaif: (\d+) writes, \d+ ticks, (\d+) silence blocks, close 0", output)
		if counts != [("85", "3"), ("84", "2"), ("24", "3")]:
			raise ValueError(f"Unexpected underrun counts: {counts}")
	if mode in ("click", "isi", "mixer", "tails"):
		trace = (directory / "emu.log").read_text(errors="replace")
		mono = re.findall(r"WRITE\[1\] 42: (..)", trace)
	if mode == "tails":
		if mono != ["02", "00"] * 8:
			raise ValueError(f"Expected one speaker enable and disable per stream, got {mono}")
	elif mode in ("click", "isi", "mixer"):
		triggers = [value for value in mono if int(value, 16) & 8]
		expected = ["0A"] * 4 if mode == "mixer" else ["08"] * 2
		if triggers != expected:
			raise ValueError(f"Unexpected PASIC click writes {triggers}")
		print(f"PASIC triggers {triggers}")
	if mode in ("mmf", "smf") and "Mdaif:" in output:
		raise RuntimeError("Audio player rendered MIDI through PCM")
	if mode in ("mixer", "shared"):
		if re.search(r"\b[1-9]\d* silence blocks", output):
			raise ValueError("Unexpected silence during PCM playback")
	if capture:
		check_capture(wav.read_bytes(), mode)


def check_midi_envelope(wav, plain_starts):
	end = (len(wav) - 44) // 192
	for channel in range(2):
		def level(start):
			data = struct.unpack_from("<3840h", wav, 44 + start * 192)
			return amplitude(data[channel::2], 879)

		def attack(start, stop):
			data = struct.unpack_from(f"<{(stop - start) * 96}h", wav, 44 + start * 192)[channel::2]
			for i in range(5 * 48, len(data)):
				if abs(data[i]) > 5 and max(map(abs, data[i - 240:i])) <= 5:
					return start + i // 48
			raise ValueError(f"Missing MIDI attack after {start} ms")

		fade = attack(end - 3100, end - 2600)
		plain = plain_starts[channel]
		ramp = fade - 580
		length = plain - fade
		up = [level(ramp + t) / max(1, level(plain + t)) for t in (40, 120, 200, 300)]
		down = [level(plain - t) / max(1, level(plain + length - t)) for t in (180, 140, 100, 60)]
		if not 0 < up[0] < up[1] < up[2] < up[3] or up[0] > up[3] * 0.4:
			raise ValueError(f"Incorrect MIDI attack on channel {channel}: {up}")
		if not down[0] > down[1] > down[2] > down[3] > 0 or down[3] > down[0] * 0.35:
			raise ValueError(f"Incorrect MIDI fade on channel {channel}: {down}")


def check_midi_tempo(wav):
	raw = struct.unpack_from("<240000h", wav, 44 + 3100 * 192)
	for channel in range(2):
		side = raw[channel::2]
		first = next((i for i in range(80 * 48, 620 * 48)
			if abs(side[i]) > 5 and max(map(abs, side[i - 80 * 48:i])) <= 5), None)
		if first is None:
			raise ValueError(f"Missing tempo test attack on channel {channel}")
		for start, expected, other in ((170, 879, 1046), (340, 1046, 879), (555, 1046, 879)):
			note = side[first + start * 48:first + (start + 90) * 48]
			if amplitude(note, expected) < 3 * max(1, amplitude(note, other)):
				raise ValueError(f"Incorrect MIDI tempo at {start} ms on channel {channel}")
		for ms in range(270, 350, 5):
			note = side[first + (ms - 10) * 48:first + (ms + 10) * 48]
			if amplitude(note, 1046) > amplitude(note, 879):
				break
		if abs(ms - 300) > 15:
			raise ValueError(f"Incorrect embedded tempo boundary on channel {channel}: {ms}")
		last = first + 640 * 48
		for i in range(last, first + 1000 * 48):
			if abs(side[i]) > 5:
				last = i
			elif i - last >= 15 * 48:
				break
		else:
			raise ValueError(f"Missing release after live tempo change on channel {channel}")
		duration = (last - first) / 48
		# The remaining 900 ms at 125 BPM and 1.6x takes 225 ms, followed by five 20 ms release frames.
		if abs(duration - (600 + 225 + 100)) > 40:
			raise ValueError(f"Incorrect live tempo duration on channel {channel}: {duration}")
		print(f"MIDI tempo transition on channel {channel} near {ms} ms, release at {duration:.1f} ms")
		check_midi_programs(side[last:], channel)


def check_midi_programs(side, channel):
	flute = side[250 * 48:340 * 48]
	violin = side[750 * 48:840 * 48]
	if min(amplitude(flute, 440), amplitude(flute, 1318)) < 4 * max(1, amplitude(flute, 879), amplitude(flute, 2637)):
		raise ValueError(f"Missing MIDI program 73 on channel {channel}")
	if min(amplitude(violin, 2637), amplitude(violin, 3077)) < 3 * max(1, amplitude(violin, 440)):
		raise ValueError(f"Missing live MIDI program 40 on channel {channel}")
	print(f"MIDI programs 73 and 40 on channel {channel}")


def check_midi_messages(wav):
	raw = struct.unpack_from("<192000h", wav, 44 + 5000 * 192)
	left = raw[::2]
	right = raw[1::2]
	last = 0
	for i in range(1100 * 48):
		if max(abs(left[i]), abs(right[i])) > 5:
			if i - last > 70 * 48:
				break
			last = i
	else:
		raise ValueError("Missing live MIDI notes after the program test")
	for channel, side in enumerate((left, right)):
		for ms in (170, 270):
			note = side[i + ms * 48:i + (ms + 70) * 48]
			if min(amplitude(note, hz) for hz in (440, 1046)) < 5:
				raise ValueError(f"Missing live MIDI note after resume at {ms} ms on channel {channel}")
		before = amplitude(note, 440)
		held = side[i + 470 * 48:i + 550 * 48]
		if amplitude(held, 1046) < 3 or amplitude(held, 440) > before / 10:
			raise ValueError("CC7 failed to mute only A4")
		release = side[i + 820 * 48:i + 870 * 48]
		if amplitude(release, 1046) > amplitude(held, 1046) / 10:
			raise ValueError("Missing live MIDI Note Off")
	print(f"Live MIDI attack at {5000 + i / 48:.1f} ms, A4 muted while C5 continues")


def check_midi_repeats(wav):
	end = (len(wav) - 44) // 192
	if not 11000 <= end <= 13000:
		raise ValueError("Unexpected MMF MIDI capture duration")
	plain_starts = []
	for offset, window, interval in ((4600, 300, 555), (2510, 160, 500), (1420, 160, 805)):
		start = 44 + (end - offset) * 192
		raw = struct.unpack_from(f"<{(interval + window + 140) * 96}h", wav, start)
		for channel in range(2):
			side = raw[channel::2]
			first = next((i for i in range(5 * 48, window * 48)
				if abs(side[i]) > 5 and max(map(abs, side[i - 5 * 48:i])) <= 5), None)
			if first is None:
				raise ValueError(f"Missing first MIDI attack on channel {channel}")
			if interval == 500:
				plain_starts.append(end - offset + first // 48)
			threshold = max(map(abs, side)) / 2
			second = next((i for i in range(first + (interval - 20) * 48, len(side)) if abs(side[i]) > threshold), None)
			if second is None or abs(second - first - 48 * interval) > 48:
				raise ValueError(f"Incorrect MIDI repeat interval on channel {channel}: {first}, {second}")
			if interval == 555:
				for onset in (first, second):
					note = side[onset + 40 * 48:onset + 140 * 48]
					if min(amplitude(note, 440), amplitude(note, 879)) < 3 * max(1, amplitude(note, 523)):
						raise ValueError(f"Pitch changed at double speed on channel {channel}")
			if interval > 500:
				gap = side[second - 35 * 48:second - 10 * 48] if interval == 555 else side[second - 55 * 48:second - 15 * 48]
				if max(map(abs, gap)) > 5:
					raise ValueError(f"MIDI still audible in repeat gap on channel {channel}")
			print(f"MIDI repeat interval on channel {channel}: {(second - first) / 48:.2f} ms")
	return plain_starts


def check_capture(wav, mode):
	if (wav[:4] != b"RIFF" or wav[8:16] != b"WAVEfmt " or wav[36:40] != b"data"
			or struct.unpack_from("<HHIIHH", wav, 20) != (1, 2, 48000, 192000, 4, 16)):
		raise ValueError("Expected 48 kHz stereo S16LE capture")
	if mode == "smf":
		for start in (80, 455, (len(wav) - 44) // 192 - 105):
			check_tones(wav, start, (879,))
		return
	if mode == "mmf":
		check_midi_tempo(wav)
		check_midi_messages(wav)
		plain_starts = check_midi_repeats(wav)
		check_midi_envelope(wav, plain_starts)
		end = (len(wav) - 44) // 192
		notes = [(150, 879, 1046), (500, 1046, 879), (1000, 1046, 879), (2700, 1046, 879)]
		notes.extend((start, 879, 1046) for start in (1500, 2200, end - 2250, end - 1750, end - 1150, end - 345))
		check_notes(wav, notes)
	elif mode == "bank":
		check_bank(wav)
	elif mode == "player":
		check_release(wav, 900, 1300, 1700)
		end = (len(wav) - 44) // 192
		check_notes(wav, [(150, 879, 1046), (500, 1046, 879), (1700, 1046, 879),
			(end - 1150, 1046, 879), (end - 750, 879, 1046), (end - 350, 1046, 879)])
	elif mode == "irq":
		check_irq(wav)
	elif mode == "shared":
		check_shared(wav)
	elif mode == "tails":
		check_tails(wav)
	elif mode == "oscillators":
		check_tones(wav, 120, (697, 1209, 2600))
		check_tones(wav, 420, (2600,))
		samples = struct.unpack_from("<9600h", wav, 44 + 420 * 192)
		for channel in range(2):
			side = samples[channel::2]
			if max(amplitude(side, hz) for hz in (697, 1209)) > amplitude(side, 2600) / 20:
				raise ValueError("Old oscillators still playing after the transition")
		check_tones(wav, 1020, (770, 2000, 1336))
		check_tone_overlay(wav)
		for start in (720, 1320):
			samples = struct.unpack_from("<9600h", wav, 44 + start * 192)
			if max(map(abs, samples)) > 3:
				raise ValueError(f"Oscillators audible during rest at {start} ms")
	elif mode == "isi":
		check_tones(wav, 120, (1397,))
		check_tones(wav, 300, (440, 880))
		check_tones(wav, 500, (697, 1209))
		check_click(wav, 0, 40)
		check_avkon(wav)
	elif mode == "mixer":
		check_mixer(wav)
	elif mode == "rates":
		check_rates(wav)
	elif mode == "underrun":
		check_underrun(wav)
	else:
		check_click(wav, 0, None)


def check_release(wav, before, quiet, after):
	def peak(ms):
		samples = struct.unpack_from("<9600h", wav, 44 + ms * 48 * 4)
		return max(map(abs, samples))

	chord = peak(before)
	tail = peak(quiet)
	restart = peak(after)
	print(f"Stereo peaks before release {chord}, tail {tail}, restart {restart}")
	if chord < 20 or restart < 20 or tail * 20 > min(chord, restart):
		raise ValueError("Expected a quiet interval between the two passages")


def check_irq(wav):
	end = (len(wav) - 44) // 192
	for channel in range(2):
		for ms in (80, 320):
			samples = struct.unpack_from("<4800h", wav, 44 + ms * 192)[channel::2]
			if amplitude(samples, 3000) < 20:
				raise ValueError(f"PCM missing around IRQ loss at {ms} ms on channel {channel}")
		for offset, expected, other in [(1850, 879, 1046), (1350, 1046, 879), (800, 879, 1046), (280, 1046, 879)]:
			samples = struct.unpack_from("<9600h", wav, 44 + (end - offset) * 192)[channel::2]
			if amplitude(samples, expected) < max(3, 3 * amplitude(samples, other)):
				raise ValueError(f"Missing MIDI {expected} Hz at {end - offset} ms on channel {channel}")
		print(f"Channel {channel}: PCM resumed and both MIDI notes played after IRQ loss and on replay")


def check_midi_range(wav):
	for start in range(2300, 3200, 5):
		data = struct.unpack_from("<480h", wav, 44 + start * 192)
		if amplitude(data[::2], 3000) > 15:
			break
	else:
		raise ValueError("Missing 3000 Hz PCM during MIDI range trial")

	reference = []
	for phase, program in enumerate((None, 0, 40, 73)):
		for index, peak in enumerate((32640, 4080, 16320)):
			ms = start + 240 + phase * 720 + index * 240 + 90
			data = struct.unpack_from("<9600h", wav, 44 + ms * 192)
			samples = data[::2]
			level = amplitude(samples, 3000)
			if level < 20 or amplitude(samples, 9000) > level * 0.02 or max(map(abs, data)) >= 32767:
				raise ValueError(f"Missing or distorted PCM at {ms} ms")
			if program is None:
				if max(amplitude(samples, hz) for hz in (440, 880, 1320)) > 3:
					raise ValueError(f"Unexpected MIDI signal at {ms} ms")
				reference.append(level)
				continue
			if abs(level / reference[index] - 1) > 0.05:
				raise ValueError(f"PCM changed with MIDI program {program} at {ms} ms")
			first, second, third = [amplitude(samples, hz) for hz in (440, 880, 1320)]
			if program == 0:
				present = second > max(1, first, third)
			elif program == 40:
				present = third > max(5, 1.5 * second, 2 * first)
			else:
				present = first > max(3, 5 * second)
			if not present:
				raise ValueError(f"Wrong MIDI program {program} at {ms} ms: {first}, {second}, {third}")
			print(f"Program {program}, PCM {peak} -> {level:.1f}, A4 harmonics {first:.1f}, {second:.1f}, {third:.1f}")
	if not reference[1] < reference[2] < reference[0]:
		raise ValueError(f"PCM input steps lost: {reference}")


def check_shared(wav):
	check_midi_range(wav)
	end = (len(wav) - 44) // 192
	for start in (350, end - 2240):
		for ms in range(start, start + 600, 4):
			samples = struct.unpack_from("<384h", wav, 44 + ms * 192)
			for channel in range(2):
				if amplitude(samples[channel::2], 3000) < 100:
					raise ValueError(f"PCM dropout across standby at {ms} ms on channel {channel}")
	windows = [
		(350, True, True), (600, False, True), (950, True, True), (1350, True, False),
		(1540, True, True), (1700, False, True), (1900, False, True),
		(end - 2240, True, True), (end - 1850, False, True), (end - 1490, True, True), (end - 1050, False, True),
	]
	for start, midi, pcm in windows:
		samples = struct.unpack_from("<9600h", wav, 44 + start * 192)
		for channel in range(2):
			side = samples[channel::2]
			note, shifted, tone, spur = [amplitude(side, hz) for hz in (440, 659, 3000, 9000)]
			if (note > 5) != midi or shifted > max(5, note / 3):
				raise ValueError(f"Unexpected MIDI at {start} ms on channel {channel}: {note}, {shifted}")
			if (tone > 10) != pcm or spur > max(5, tone / 10):
				raise ValueError(f"Unexpected PCM at {start} ms on channel {channel}: {tone}, {spur}")
		print(f"{start} ms: 440 Hz {note:.1f}, 3 kHz {tone:.1f}")

	for channel in range(2):
		levels = []
		for start in (1540, 1580, 1700):
			side = struct.unpack_from("<4800h", wav, 44 + start * 192)[channel::2]
			levels.append((amplitude(side, 440), amplitude(side, 3000)))
		notes, tones = zip(*levels)
		if not notes[0] > notes[1] > 3 or notes[2] > 1 or min(tones) < max(tones) * 0.95:
			raise ValueError(f"MIDI fade affected shared playback on channel {channel}: {levels}")

	for offset, mixed in [(640, True), (200, False)]:
		samples = struct.unpack_from("<9600h", wav, 44 + (end - offset) * 192)
		for channel in range(2):
			side = samples[channel::2]
			levels = [amplitude(side, hz) for hz in (2000, 4000)]
			other = amplitude(side, 3000)
			if min(levels) < 10 or amplitude(side, 6000) > min(levels) / 10:
				raise ValueError(f"Missing or distorted mix on channel {channel} at {end - offset} ms: {levels}")
			if (other > 10) != mixed:
				raise ValueError(f"Unexpected second input at {end - offset} ms on channel {channel}: {other}")
			print(f"{end - offset} ms: channel {channel}, 2000 and 4000 Hz {levels}")


def check_bank(wav):
	notes = [(150, 879, 986), (500, 986, 879), (2300, 879, 1175)]
	check_release(wav, 1500, 2100, 2300)
	samples = struct.unpack_from("<4800h", wav, 44 + 2450 * 192)
	for channel in range(2):
		side = samples[channel::2]
		level = amplitude(side, 854)
		if level < 3 * max(1, amplitude(side, 879)):
			raise ValueError(f"Missing live -50 cent shift on channel {channel}")
		print(f"2450 ms: channel {channel} 854 Hz amplitude {level:.1f}")
	check_notes(wav, notes)


def check_notes(wav, notes):
	for start, expected, other in notes:
		samples = struct.unpack_from("<9600h", wav, 44 + start * 48 * 4)[::2]
		level = amplitude(samples, expected)
		if level < 3 or level < 3 * amplitude(samples, other):
			raise ValueError(f"Missing {expected} Hz at {start} ms, amplitude {level:.1f}")
		print(f"{start} ms: {expected} Hz amplitude {level:.1f}")


def speaker_samples(wav):
	stereo = struct.unpack_from(f"<{(len(wav) - 44) // 2}h", wav, 44)
	return [(a + b) / 2 for a, b in zip(stereo[::2], stereo[1::2])]


def check_tones(wav, start, frequencies):
	samples = struct.unpack_from("<9600h", wav, 44 + start * 192)
	for channel in range(2):
		levels = [amplitude(samples[channel::2], hz) for hz in frequencies]
		if min(levels) < 5 or min(levels) < max(levels) / 8:
			raise ValueError(f"Missing tone at {start} ms on channel {channel}: {frequencies} {levels}")
		if max(map(abs, samples[channel::2])) >= 32767:
			raise ValueError(f"Clipped tone at {start} ms on channel {channel}")
	print(f"{start} ms: {frequencies} Hz present on both channels")


def check_click(wav, begin, end, carrier_hz=None):
	stop = 44 + end * 192 if end is not None else len(wav)
	samples = struct.unpack(f"<{(stop - 44 - begin * 192) // 2}h", wav[44 + begin * 192:stop])
	# Seven cycles at 2881 Hz have thirteen internal edges. Third differences suppress PCM and DTMF.
	edges = [round(i * 48000 / (2 * 2881)) for i in range(1, 14)]
	for channel in range(2):
		side = samples[channel::2]
		diff = [d - 3 * c + 3 * b - a for a, b, c, d in zip(side, side[1:], side[2:], side[3:])]
		scores = [sum((-1 if j & 1 else 1) * diff[i + offset] for j, offset in enumerate(edges)) / len(edges)
			for i in range(len(diff) - edges[-1])]
		if not scores:
			raise ValueError("Truncated PASIC capture")
		def complete(i):
			return all((-1 if j & 1 else 1) * diff[i + offset] >= scores[i] / 4 for j, offset in enumerate(edges))

		hits = [i for i, score in enumerate(scores) if score >= 220 and complete(i)]
		if not hits or hits[-1] - hits[0] > 117:
			raise ValueError(f"Expected a single PASIC click after {begin} ms on channel {channel}")
		index = max(hits, key=scores.__getitem__)
		peak = scores[index]
		start = index + 2
		if carrier_hz:
			step = -2j * math.pi * carrier_hz / 48000
			window = [(1 - math.cos(2 * math.pi * i / 1920)) * cmath.exp(step * i) for i in range(1920)]
			onset = begin * 48 + start
			levels = []
			for frame in (onset - 1920, onset + 117):
				data = struct.unpack_from("<3840h", wav, 44 + frame * 4)[channel::2]
				levels.append(sum(v * w for v, w in zip(data, window)) * cmath.exp(step * frame) / 960)
			before, after = levels
			if min(abs(before), abs(after)) < 5:
				raise ValueError(f"Missing {carrier_hz} Hz PCM around PASIC click on channel {channel}")
			shift = cmath.phase(after / before)
			if abs(shift) > 0.1:
				raise ValueError(f"{carrier_hz} Hz PCM phase jumped {shift:.3f} rad across PASIC click near frame {onset} on channel {channel}")
		if not begin and abs(start - 120) > 2:
			raise ValueError(f"Unexpected PASIC wakeup at frame {start} on channel {channel}")
		print(f"PASIC click at {begin + start / 48:.2f} ms on channel {channel}, edge response {peak:.1f}")


def check_avkon(wav):
	end = (len(wav) - 44) // 192
	if end < 7450:
		raise ValueError("Incomplete ISI tune capture")
	stereo = struct.unpack_from(f"<{end * 96}h", wav, 44)
	for channel in range(2):
		side = stereo[channel::2]
		quiet = next((i // 48 for i in range(3000 * 48, 2000 * 48, -1) if abs(side[i]) > 10), None)
		avkon = next((i // 48 for i in range(3000 * 48, 6600 * 48) if abs(side[i]) > 10), None)
		if quiet is None or avkon is None or not 4000 <= avkon - quiet <= 4150:
			raise ValueError(f"Incorrect Avkon 0409 rest on channel {channel}: {quiet} to {avkon} ms")
		if end < avkon + 1140:
			raise ValueError("Truncated final note")
		note = side[10 * 48:25 * 48]
		if amplitude(note, 1397) < max(10, 0.65 * max(map(abs, note))):
			raise ValueError(f"Missing 1397 Hz navigation note after PASIC click on channel {channel}")
		# Each new tune opens its own route. Locate the gap after the preceding note.
		def next_tune(begin, limit):
			last = begin * 48
			for i in range(last, min(limit * 48, len(side))):
				if abs(side[i]) <= 10:
					continue
				if i - last >= 10 * 48:
					return i // 48
				last = i
			raise ValueError(f"Missing tune boundary after {begin} ms on channel {channel}")

		repeat = next_tune(avkon + 450, avkon + 570)
		notes = [(850, 425),
			(avkon + 30, 587), (avkon + 220, 880), (avkon + 280, 784),
			(avkon + 340, 880), (avkon + 410, 1175), (repeat + 40, 425),
			(repeat + 250, 425), (repeat + 450, 880), (repeat + 580, 880)]
		notes.extend((start, 425) for start in range(quiet - 1260, quiet - 1060, 20))
		notes.extend((start, 425) for start in range(quiet - 960, quiet - 40, 20))
		for start, hz in notes:
			samples = side[start * 48:(start + 20) * 48]
			level = amplitude(samples, hz)
			if level < 10 or level < 0.65 * max(map(abs, samples)):
				raise ValueError(f"Missing {hz} Hz note at {start} ms on channel {channel}")
		for start in (avkon + 120, repeat + 140, repeat + 350):
			samples = side[start * 48:(start + 20) * 48]
			if max(map(abs, samples)) > 3:
				raise ValueError(f"Missing rest at {start} ms on channel {channel}")
		camera_start = next_tune(repeat + 590, repeat + 720)
		camera = [i for i in range(camera_start * 48, (camera_start + 100) * 48) if abs(side[i]) > 10]
		if not camera or not 55 * 48 <= camera[-1] - camera[0] <= 70 * 48:
			raise ValueError(f"Incorrect camera tone duration on channel {channel}")
		onset = camera[0]
		peak = max(map(abs, side[onset:onset + 6 * 48]))
		steady = max(map(abs, side[onset + 6 * 48:onset + 52 * 48]))
		if peak > 2 * steady:
			raise ValueError(f"Camera tone onset peak {peak} exceeds twice the steady peak {steady} on channel {channel}")
		for offset in (6, 22, 38):
			start = camera[0] + offset * 48
			samples = side[start:start + 16 * 48]
			if amplitude(samples, 1397) < max(10, 0.65 * max(map(abs, samples))):
				raise ValueError(f"Missing 1397 Hz camera tone on channel {channel} at {offset} ms")
		print(f"Camera tone on channel {channel} lasted {(camera[-1] - camera[0]) / 48:.2f} ms")
		fallback = next_tune(camera_start + 50, camera_start + 200)
		if end < fallback + 150:
			raise ValueError("Truncated software tone capture")
		samples = side[(fallback + 10) * 48:(fallback + 110) * 48]
		levels = [amplitude(samples, hz) for hz in (440, 5000)]
		if min(levels) < max(50, 0.5 * max(levels)):
			raise ValueError(f"Incorrect software tone levels on channel {channel}: {levels}")
		for offset in range(0, end - fallback - 9, 10):
			start = (fallback + offset) * 48
			level = amplitude(side[start:start + 480], 5000)
			if (offset < 120 and level < levels[1] * 0.7) or (offset >= 130 and level > levels[1] * 0.05):
				raise ValueError(f"Incorrect software tone duration on channel {channel} at {offset} ms")
		print(f"Software tone on channel {channel}: 440 and 5000 Hz for 120 ms")
		print(f"Channel {channel}: Avkon 0407-0409, {avkon - quiet} ms quiet, 03F6 and time unit change")


def check_dtmf_sequence(wav, mixer_start):
	# A 30 ms Hann window separates the 852 Hz row from the stronger 1 kHz PCM carrier.
	window = [1 - math.cos(2 * math.pi * i / 1440) for i in range(1440)]
	for channel in range(2):
		digits = []
		for ms in range(mixer_start - 650, mixer_start - 60, 10):
			samples = struct.unpack_from("<2880h", wav, 44 + ms * 192)
			side = [v * w for v, w in zip(samples[channel::2], window)]
			pcm, row, nine, seven = [amplitude(side, hz) for hz in (1000, 852, 1477, 1209)]
			if pcm < 10:
				raise ValueError(f"PCM lost during DTMF at {ms} ms")
			if min(row, nine) > 0.08 * pcm:
				digits.append("9")
			elif min(row, seven) > 0.08 * pcm:
				digits.append("7")
			elif max(row, nine, seven) < 0.05 * pcm:
				digits.append("-")
			else:
				digits.append("?")
		sequence = "".join(digits)
		if not re.fullmatch(r"[-?]*9{14,18}[?]?-{12,16}[?]?7{8,}", sequence):
			raise ValueError(f"Incorrect DTMF timing on channel {channel}, 10 ms steps: {sequence}")
		print(f"Channel {channel}: digit 9, rest, held digit 7 over continuous PCM")


def check_mixer(wav):
	# The mono fixture changes volume after twelve 40 ms buffers. Check two periods per window.
	for start in range(100, 1000, 4):
		samples = struct.unpack_from("<384h", wav, 44 + start * 192)
		for channel in range(2):
			if amplitude(samples[channel::2], 500) < 10:
				raise ValueError(f"PCM dropout during volume change at {start} ms on channel {channel}")
	print("500 Hz PCM present throughout the volume change on both channels")

	for start in range(1000, 1440, 2):
		samples = struct.unpack_from("<384h", wav, 44 + start * 192)
		if amplitude(samples[::2], 1000) > max(10, 2 * amplitude(samples[::2], 500)):
			break
	else:
		raise ValueError("Missing alternating receiver buffers")
	for index in range(20):
		hz = 500 if index & 1 else 1000
		offset = start + index * 20 + 6
		samples = struct.unpack_from("<768h", wav, 44 + offset * 192)
		for channel in range(2):
			side = samples[channel::2]
			if amplitude(side, hz) < max(10, 5 * amplitude(side, 1500 - hz)):
				raise ValueError(f"Incorrect receiver half {index} on channel {channel} at {offset} ms")
	print(f"20 alternating receiver buffers from {start} ms on both channels")

	end = (len(wav) - 44) // 192
	onset_window = [1 - math.cos(2 * math.pi * i / 960) for i in range(960)]

	def find_mix(start, stop):
		for ms in range(start, min(stop, end - 569), 5):
			samples = struct.unpack_from("<1920h", wav, 44 + ms * 192)
			left = [x * w for x, w in zip(samples[::2], onset_window)]
			if amplitude(left, 3000) > 20 and amplitude(left, 1000) > 10:
				return ms
		raise ValueError(f"Missing mixed PCM onset after {start} ms")

	mixer_start = find_mix(2200, end - 1100)
	second = find_mix(mixer_start + 590, mixer_start + 900) - mixer_start
	check_tones(wav, mixer_start - 630, (697, 1000, 1209))
	check_dtmf_sequence(wav, mixer_start)
	for onset, hz in ((mixer_start, 3000), (mixer_start + second, 1000)):
		check_click(wav, onset + 130, onset + 300, hz)
	window = [1 - math.cos(2 * math.pi * i / 2400) for i in range(2400)]
	reference = {}
	for offset, expected in [
		(80, (1000, 3000, 697, 1209)),
		(360, (3000, 852, 1477)),
		(520, (3000,)),
		(second + 80, (1000, 3000, 697, 1209)),
		(second + 360, (1000, 852, 1477)),
		(second + 520, (1000,)),
	]:
		samples = struct.unpack_from("<4800h", wav, 44 + (mixer_start + offset) * 192)
		for channel in range(2):
			side = [v * w for v, w in zip(samples[channel::2], window)]
			for hz in (1000, 3000, 697, 1209, 852, 1477):
				level = amplitude(side, hz)
				if (level > 10) != (hz in expected):
					raise ValueError(f"Unexpected {hz} Hz level {level:.1f} at {mixer_start + offset} ms on channel {channel}")
				if hz not in (1000, 3000) or hz not in expected:
					continue
				if offset == 80:
					reference[channel, hz] = level
					continue
				ratio = level / reference[channel, hz]
				if hz == 1000 and not 0.18 < ratio < 0.42:
					raise ValueError(f"PCM0 EQ ratio {ratio:.3f} at {mixer_start + offset} ms on channel {channel}")
				if hz == 3000 and not 0.95 < ratio < 1.05:
					raise ValueError(f"PCM1 level ratio {ratio:.3f} at {mixer_start + offset} ms on channel {channel}")
		print(f"{mixer_start + offset} ms: {expected} Hz on both channels")


def check_tone_overlay(wav):
	window = [1 - math.cos(2 * math.pi * i / 4800) for i in range(4800)]
	for rate, starts in [(44100, (1600, 1920, 2280, 2580)), (48000, (2880, 3190, 3490, 3780))]:
		carrier = rate // 20
		for channel in range(2):
			for phase, start in enumerate(starts):
				samples = struct.unpack_from("<9600h", wav, 44 + start * 192)[channel::2]
				side = [v * w for v, w in zip(samples, window)]
				level = amplitude(side, carrier)
				third = amplitude(side, 3 * carrier)
				tones = [amplitude(side, hz) for hz in (697, 1209, 1633)]
				if phase == 0:
					quiet = level
				if level < 10 or third > 0.05 * level:
					raise ValueError(f"Bad {carrier} Hz carrier at {start} ms: {level:.1f}, third harmonic {third:.1f}")
				if phase == 1 and abs(level - quiet) > 0.05 * quiet:
					raise ValueError(f"PCM gain changed during overlay at {start} ms")
				if phase >= 2 and level < quiet * 1.1:
					raise ValueError(f"Missing full-scale PCM at {start} ms")
				if phase in (1, 2):
					if min(tones) < 10 or min(tones) < 0.8 * max(tones):
						raise ValueError(f"Bad DSP tones at {start} ms: {tones}")
				elif max(tones) > 0.01 * level + 2:
					raise ValueError(f"Unexpected DSP tones at {start} ms: {tones}")
	speaker = speaker_samples(wav)

	def level_at(start, hz):
		samples = speaker[start * 48:(start + 100) * 48]
		if len(samples) != 4800:
			raise ValueError("Truncated oscillator capture")
		return amplitude([v * w for v, w in zip(samples, window)], hz)

	for rate, starts in [(44100, (4050, 4370, 4700, 5010)), (48000, (5330, 5660, 5960, 6260))]:
		single, triple, low, high = [level_at(start, hz)
			for start, hz in zip(starts, (rate // 16, rate // 16, 51, 3999))]
		if single < 50 or not 2.5 * single < triple < 3.3 * single:
			raise ValueError(f"Unexpected aligned oscillator levels at {rate} Hz: {single}, {triple}")
		if min(low, high) < 0.7 * triple:
			raise ValueError(f"Missing 51 or 3999 Hz overlay at {rate} Hz")
	quiet, first, second = [level_at(start, 997) for start in (6550, 6850, 7160)]
	if min(first, second) < max(50, 10 * quiet):
		raise ValueError("Missing 997 Hz overlay on PCM pulses")
	mix = memoryview(wav)[44 + 1450 * 192:]
	peak = max(abs(v) for v, in struct.iter_unpack("<h", mix))
	if peak >= 32767:
		raise ValueError("Clipped PCM and tone mix")
	print(f"44.1 and 48 kHz speaker mix peak {peak}, {20 * math.log10(32767 / peak):.1f} dB headroom")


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
