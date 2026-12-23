"""Run a TextShell guest audio regression."""
from pathlib import Path
import cmath
import math
import os
import re
import struct
import subprocess
import sys
import time
import wave

from accessory_board import accessory_board


def guest_fault(output):
	return "FAULT:" in output or re.search(r"^Exc \d+ Cpsr=", output, re.M) is not None


def run_guest(directory, mode, image="test.bin"):
	result = {
		"hotplug": "Hotplug", "speech": "Speech", "wired": "Wired", "decoder": "MP3 decoder", "devsession": "DevSession", "effects": "Effects", "eqscope": "EqScope", "streams": "Streams", "position": "Position", "native": "Native audio", "mmf": "MMF MIDI", "smf": "Audio MIDI",
		"history": "History", "spatial": "Spatial", "jtab": "EQ", "equalizer": "EQ", "drain": "PCM drain", "drain-short": "PCM drain",
		"bank": "MIDI playback", "player": "MIDI client", "irq": "Audio IRQ", "recovery": "MIDI recovery", "shared": "MIDI shared",
		"devtone": "DevTone", "devrecord": "DevRecord", "mic": "Microphone", "click": "Key click", "script": "Audio script", "startup": "Mdaif startup", "mixer": "Mdaif startup", "rates": "PCM rate",
		"oscillators": "DSP oscillator", "pulses": "DSP oscillator", "isi": "ISI audio", "tails": "PCM tails", "underrun": "PCM underrun",
	}[mode]
	result += " regression result "
	serial = directory / "boot.log"
	serial.unlink(missing_ok=True)
	flash = directory / image
	cmd = ["tools/run.sh", flash, serial, "--rw"]
	wav = flash.with_suffix(".wav")
	wav.unlink(missing_ok=True)
	capture = mode in ("speech", "spatial", "wired", "eqscope", "effects", "devrecord", "devtone", "devsession", "streams", "position", "native", "jtab", "equalizer", "drain", "drain-short", "mmf", "smf", "bank", "player", "irq", "shared", "click", "tails", "underrun", "rates", "mixer", "isi", "oscillators", "pulses")
	env = os.environ.copy()
	changes = []
	if mode in ("wired", "mic", "speech"):
		board = Path("../pmb887x-emu/hwdb/board") / (env.get("BOARD", "siemens-el71") + ".toml")
		device = "HEADSET_MIC"
		if mode == "wired":
			board = accessory_board(directory, board)
			device = "MUSIC_CABLE"
		config = directory / "accessory-audio.toml"
		config.write_text(f'[board]\nextends = "{os.path.relpath(board, directory)}"\n'
			f'[peripheral.{device}.props]\naudiodev = "external"\n')
		env["SIMBA_BOARD_CONFIG"] = str(config)
	if mode == "wired":
		cmd.extend(["--accessory", "headset-stereo"])
		changes = [
			("Wired press stereo", "test-57"), ("PhyWAS button 1", "headset-stereo"),
			("Wired playing 1", "none"), ("Wired done 2", "headset-mono"),
			("Wired press mono", "test-5f"), ("Wired release mono", "headset-mono"),
			("Wired press again", "test-5f"), ("Wired unplug held", "none"),
			("Wired insert held", "test-57"), ("Wired charger on", "charger-on"),
			("Wired release held", "headset-stereo"), ("Wired charger off", "charger-off"),
			("Wired remove stereo", "none"), ("Wired cable", "music-cable"), ("Wired playing 4", "none"),
			("Wired reconnect", "headset-stereo"), ("Wired MP3 unplug", "none"),
		]
	if mode == "mixer":
		cmd.extend(["--accessory", "none"])
		changes = [("Receiver insert", "headset-mono"), ("Receiver remove", "none")]
		if env.get("BOARD") == "siemens-e71":
			changes.extend([("Receiver reinsert", "headset-stereo"), ("Receiver reopening", "none")])
	if mode == "hotplug":
		cmd.extend(["--accessory", "none", "--trace-io", "PMIC", "--"])
		changes = [("Hotplug insert", "headset-stereo"), ("Hotplug swap", "headset-mono"), ("Hotplug remove", "none")]
	if mode == "speech":
		cmd.extend(["--accessory", "none", "--trace-io", "PMIC", "--trace-log", "HEADSET_MIC"])
		changes = [("Speech insert 0", "headset-mono"), ("Speech remove 0", "none"),
			("Speech insert 1", "headset-stereo"), ("Speech remove 1", "none")]
	if mode == "player":
		cmd.extend(["--accessory", "none"])
		changes = [("MIDI insert", "headset-stereo"), ("Tone unplug", "none")]
	if mode == "mic":
		cmd.extend(["--accessory", "none", "--trace-log", "MICROPHONE,HEADSET_MIC", "--trace-io", "PMIC,DSP.AFE"])
		changes = [("Mic mono", "headset-mono"), ("Mic unplug", "none"), ("Mic stereo", "headset-stereo")]
	if mode in ("wired", "click", "isi", "mixer", "tails"):
		cmd.extend(["--trace-io", "PMIC"])
	if mode in ("mic", "devrecord"):
		source = directory / "mic.wav"
		with wave.open(str(source), "wb") as stream:
			stream.setparams((1, 2, 16000, 0, "NONE", ""))
			stream.writeframes(b'')
		plays = 0
		cmd.extend(["--", "-audio", f"wav,path={wav},out.frequency=48000,in-path={source}"])
	elif capture:
		cmd.extend(["--", "-audio", f"wav,path={wav},out.frequency=48000"])
	if mode == "wired":
		cable = directory / "music-cable.wav"
		cable.unlink(missing_ok=True)
		cmd.extend(["-audiodev", f"wav,id=external,path={cable},out.frequency=48000"])
	if mode in ("mic", "speech"):
		headset = directory / "headset-mic.wav"
		if mode == "speech":
			with wave.open(str(headset), "wb") as stream:
				stream.setparams((1, 2, 16000, 0, "NONE", ""))
				stream.writeframes(b"")
			plays = 0
		else:
			headset.write_bytes(source.read_bytes())
		cmd.extend(["-audiodev", f"wav,id=external,in-path={headset},path={directory / 'headset-out.wav'}"])
	if changes:
		delay = 20 if mode == "hotplug" else 0
		cmd.extend(["-global", f"accessory-connector.replug-delay-ms={delay}"])
	switching = bool(changes)
	monitor = capture or switching
	if monitor:
		cmd.extend(["-monitor", "stdio"])
	with (directory / "emu.log").open("w") as log:
		process = subprocess.Popen(cmd, env=env, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT)
		try:
			timeout = {"effects": 180, "eqscope": 300, "devtone": 200, "devsession": 180, "streams": 600, "position": 300, "native": 180, "equalizer": 180}.get(mode, 90)
			deadline = time.monotonic() + timeout
			while process.poll() is None and time.monotonic() < deadline:
				if serial.exists():
					output = serial.read_text(errors="replace")
					if changes and changes[0][0] in output:
						_, accessory = changes.pop(0)
						if accessory.startswith("charger-"):
							command = "PMIC charger " + accessory.removeprefix("charger-")
						else:
							command = f"IO_CONNECTOR accessory {accessory}"
						process.stdin.write(f"qom-set {command}\n".encode())
						process.stdin.flush()
					if mode in ("mic", "devrecord", "speech") and output.count("Mic started") > plays:
						level = 1024 if mode == "devrecord" and plays else 256
						if mode == "speech":
							inputs = [(headset, 32)]
						elif mode == "mic":
							internal, external = (32, 16) if 2 <= plays < 6 else (16, 32)
							inputs = [(source, internal), (headset, external)]
						else:
							inputs = [(source, 16 if not plays else 32)]
						for path, period in inputs:
							samples = [round(level * math.sin(i * 2 * math.pi / period)) for i in range(period)]
							with path.open("ab") as stream:
								stream.write(struct.pack(f"<{period}h", *samples) * (16000 // period))
						plays += 1
					if guest_fault(output):
						break
					if "regression result" in output:
						if mode != "wired" or result + "0" not in output or output.count("silence blocks, close") >= (8 if env.get("BOARD") == "siemens-e71" else 9):
							break
				time.sleep(0.01 if changes else 0.1)
		finally:
			try:
				if monitor:
					process.communicate(b"quit\n", timeout=10)
			finally:
				if process.poll() is None:
					process.terminate()
					process.wait(timeout=10)
	output = serial.read_text(errors="replace")
	if switching:
		with (directory / "emu.log").open(errors="replace") as trace:
			for line in trace:
				if "Error: " in line or "unknown command:" in line:
					raise RuntimeError(line.strip())
	results = [line for line in output.splitlines() if "regression result" in line]
	if changes or results != [result + "0"] or guest_fault(output):
		raise RuntimeError(output[-1024:])
	print(results[0])
	if mode in ("mic", "devrecord"):
		check_amr(directory, output)
	if mode == "mic":
		trace = (directory / "emu.log").read_text(errors="replace")
		events = re.findall(r"\[(MICROPHONE|HEADSET_MIC)\]: (start: 8000 Hz|stop)", trace)
		inputs = ["MICROPHONE"] * 4 + ["HEADSET_MIC"] + ["MICROPHONE"] * 6 + ["HEADSET_MIC"] * 4
		if events != [(device, event) for device in inputs for event in ("start: 8000 Hz", "stop")]:
			raise ValueError(f"Unexpected microphone transitions {events}")
		writes = re.findall(r"\[DSP\.AFE\] WRITE\[2\] DE75: ([0-9A-F]{4})", trace)
		states = [value for i, value in enumerate(writes) if not i or value != writes[i - 1]]
		internal = "142C" if env.get("BOARD") == "siemens-e71" else "1C30"
		vtxctrl = {"MICROPHONE": internal, "HEADSET_MIC": "1A30"}
		if states != ["0000"] + [value for device in inputs for value in (vtxctrl[device], "0000")]:
			raise ValueError(f"Unexpected AFE_VTXCTRL transitions {states}")
		print(f"AFE_VTXCTRL MIC1 {internal}, MIC2 1A30, power-down between recordings")
		mux = re.findall(r"WRITE\[1\] 57: (..)", trace)
		if [value for value in mux if value != "00"] != ["18"] * 5 or mux[-1] != "00":
			raise ValueError(f"Unexpected microphone mux {mux}")
	if mode in ("startup", "mixer") and os.environ.get("BOARD") == "siemens-e71":
		# EOpen and the queued ESetVolume each wait 200 ms before applying gain.
		first = re.search(r"First PCM after volume change in (\d+) us", output)
		if not first or int(first[1]) < 400000:
			raise ValueError("First PCM released before both E71 gain updates completed")
	if mode == "drain-short":
		trials = re.findall(r"Drain (\d+) Hz queued (\d+) consumed (\d+)", output)
		if [int(rate) for rate, _, _ in trials] != [48000, 44100, 48000]:
			raise ValueError(f"Missing DSP output cursor measurements: {trials}")
		for rate, queued, consumed in trials:
			if not 0 < int(queued) <= int(consumed):
				raise ValueError(f"Undrained DSP output at {rate} Hz: {queued} queued, {consumed} consumed")
			print(f"Drain {rate} Hz queued {queued} consumed {consumed} words")
	if mode == "mixer":
		if not re.search(r"Receiver insert.*PhyWAS Headset mono .*Receiver remove.*PhyWAS disconnected.*Mdaif alternating", output, re.S):
			raise ValueError("Missing headset change during receiver playback")
		if env.get("BOARD") == "siemens-e71":
			reopen = re.search(r"Receiver reinsert.*PhyWAS Headset stereo .*Receiver reopening.*PhyWAS disconnected.*Receiver reopened in (\d+) us", output, re.S)
			if not reopen or int(reopen[1]) < 200000:
				raise ValueError("Expected headset removal during the E71 receiver delay")
			print(f"Receiver reopened after unplug in {reopen[1]} us")
	if mode == "hotplug":
		rejected = int(env.get("BOARD") == "siemens-e71")
		if f"Hotplug pending write rejected {rejected}" not in output:
			raise ValueError("Unexpected write completion during gain update")
		if not re.search(r"Hotplug swap.*PhyWAS disconnected.*PhyWAS Headset mono .*Hotplug remove", output, re.S):
			raise ValueError("Missing stereo to mono swap")
		print(f"Hotplug pending write rejected {rejected}")
	if mode == "underrun":
		counts = re.findall(r"Mdaif: (\d+) writes, \d+ ticks, (\d+) silence blocks, close 0", output)
		if counts != [("69", "4"), ("24", "3")]:
			raise ValueError(f"Unexpected underrun counts: {counts}")
	if mode in ("click", "isi", "mixer", "tails"):
		trace = (directory / "emu.log").read_text(errors="replace")
		mono = re.findall(r"WRITE\[1\] 42: (..)", trace)
	if mode == "tails":
		if mono != ["02", "00"] * 20:
			raise ValueError(f"Expected one speaker enable and disable per stream, got {mono}")
	elif mode in ("click", "isi", "mixer"):
		triggers = [value for value in mono if int(value, 16) & 8]
		expected = ["0A"] * 6 if mode == "mixer" else ["08"] * 2
		if triggers != expected:
			raise ValueError(f"Unexpected PASIC click writes {triggers}")
		print(f"PASIC triggers {triggers}")
	if mode in ("mmf", "smf") and "Mdaif:" in output:
		raise RuntimeError("Audio player rendered MIDI through PCM")
	if mode == "position":
		closes = re.findall(r"Mdaif: \d+ writes, \d+ ticks, \d+ silence blocks, close (-?\d+)", output)
		if len(closes) < 5 or any(int(code) for code in closes):
			raise ValueError(f"Unexpected playback close results {closes}")
	if mode in ("devsession", "position", "native", "mixer", "shared"):
		if re.search(r"\b[1-9]\d* silence blocks", output):
			raise ValueError("Unexpected silence during PCM playback")
	if mode in ("devsession", "tails"):
		for rate in (44100, 48000):
			if f"DSP equalizer PCM0 {rate} Hz" not in output:
				raise ValueError(f"Missing DSP EQ installation at {rate} Hz")
	if mode == "devsession":
		writes = [int(n) for n in re.findall(r"Mdaif PCM1: (\d+) writes", output)]
		limits = [] if os.environ.get("BOARD") == "siemens-e71" else [(250, 265), (300, 315), (65, 85), (100, 115)]
		if len(writes) != len(limits) or any(not low <= n <= high for n, (low, high) in zip(writes, limits)):
			raise ValueError(f"Unexpected PCM1 writes {writes}")
		print(f"PCM1 writes {writes}")
		gains = [tuple(map(int, row)) for row in re.findall(r"Speaker gain (\d+) (\d+) (-?\d+)", output)]
		curve = [57, 22, 20, 16, 14, 10, 8, 6, 5, 3, 2]
		if os.environ.get("BOARD") == "siemens-e71":
			curve = [57, 33, 31, 27, 25, 21, 19, 15, 13, 9, 7]
		if gains != [(rate, step, gain) for rate in (44100, 48000) for step, gain in enumerate(curve)]:
			raise ValueError(f"Unexpected speaker gain codes {gains}")
	if mode == "equalizer" and "EQ profile fits 10, peak fallbacks 6" not in output:
		raise RuntimeError("Unexpected EQ profile selection")
	if capture:
		return wav.read_bytes()


def check_session_image(directory):
	from romlink import ROM_BASE, Rom, exports

	rom = Rom((directory / "hybrid.img").read_bytes(), ROM_BASE)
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


def check_overlay_continuity(blocks):
	import numpy as np

	audio = blocks[-65:].reshape(-1, 480, 2)
	bins = np.fft.rfft(audio, axis=1)
	spectrum = np.abs(bins) / 240
	for hz in (1100, 1300):
		index = hz // 100
		levels = np.minimum(spectrum[:, index, 0], spectrum[:, index + 10, 1])
		active = np.flatnonzero(levels > levels.max() * 0.3)
		if len(active) < 100 or np.max(np.diff(active)) != 1:
			raise ValueError(f"Interrupted {hz} Hz overlay in 10 ms windows")
		if hz == 1300:
			phase = np.angle(bins[active[2:-2]][:, [13, 23], [0, 1]])
			expected = 2 * np.pi * 7 * np.arange(len(phase))[:, None] / 100
			residual = np.unwrap(phase - expected, axis=0)
			print("1307/2307 Hz phase span", np.ptp(residual, axis=0))
			if np.max(np.ptp(residual, axis=0)) > 0.4:
				raise ValueError("Phase discontinuity during overlay playback")
	print("Verified uninterrupted overlay onset and restart in 10 ms windows")


def check_overlay_sum(blocks, states, reference):
	import numpy as np

	audio = blocks[-65:].astype(float)
	stages = np.array(list(states[-65:]))
	active = np.flatnonzero(stages == "c")[1:-1]
	if len(active) < 9 or not np.all(np.diff(active) == 1):
		raise ValueError("Missing simultaneous 600/1100 Hz streams")

	# The processed PCM0 waveform repeats every 300 ms, including its 66.7 Hz component.
	if not np.all(stages[-5:-2] == "a"):
		raise ValueError("Missing isolated PCM0 reference")
	solo = audio[-5:-2][(active - (len(audio) - 5)) % 3]
	phase = np.angle(np.fft.rfft(audio[active[0]], axis=0)[[110, 210], [0, 1]])
	t = np.arange(4800)[:, None] / 48000
	expected = solo + reference * np.cos(2 * np.pi * t * [1100, 2100] + phase)
	peak = np.max(abs(expected), axis=1)
	peak_error = np.max(abs(np.max(abs(audio[active]), axis=1) / peak - 1), axis=0)
	rms_error = np.sqrt(np.mean((audio[active] - expected) ** 2, axis=(0, 1)) / np.mean(expected ** 2, axis=(0, 1)))
	print(f"EL71 scalar sum peak errors {peak_error}, relative RMS errors {rms_error}")
	if np.max(peak_error) > 0.06 or np.max(rms_error) > 0.06:
		raise ValueError("PCM1 differs from the sum of calibrated PCM0 signals")


def check_media_volume(blocks, cursor, rate, e71):
	import numpy as np

	audio = blocks[cursor:cursor + 85].reshape(-1, 480, 2)
	level = np.abs(np.fft.rfft(audio[:, :, 0], axis=1)[:, 17]) / 240
	peak = level.max(initial=0)
	states = "".join("m" if x < 1 else "a" if x > 4 else "-" for x in level)
	sweep = re.search(r"a{40,}.{0,3}?m{10,}", states)
	if peak < 10 or not sweep or sweep.end() + 450 > len(level):
		raise ValueError(f"Missing {rate} Hz full volume, mute or restart")
	steps = np.array([np.median(level[i + 12:i + 32]) for i in range(sweep.end(), sweep.end() + 400, 40)])
	if steps[-1] < peak * 0.65:
		raise ValueError(f"Missing return to full volume at {rate} Hz")
	db = 20 * np.log10(np.maximum(steps, 0.1) / steps[-1])
	print(f"{rate} Hz media volume, dB", db.round(1))
	expected = [-30, -27, -21, -18, -12, -9, -6, -4.5, -1.5, 0]
	if e71:
		expected = [-36, -34, -27, -24.5, -18, -16, -9, -7, 0, 0]
		if steps[-1] < 500 or not np.allclose(db, expected, atol=1.2):
			raise ValueError(f"Unexpected {rate} Hz dynamic gain {db}")
	elif not np.allclose(db, expected, atol=0.6):
		raise ValueError(f"Unexpected {rate} Hz volume curve {db}")
	return cursor + (sweep.end() + 450) // 10


def check_spatial(wav):
	import numpy as np

	x = np.frombuffer(wav, dtype="<i2", offset=44).reshape(-1, 2).astype(float)
	active = np.flatnonzero(abs(x).max(axis=1) > 4)
	segments = np.split(active, np.flatnonzero(np.diff(active) > 4800) + 1)
	if len(segments) != 12:
		raise ValueError(f"Unexpected spatial segments {[(g[0], g[-1]) for g in segments if len(g)]}")
	for trial, rate in enumerate((48000, 48000, 44100, 44100)):
		enabled = trial % 2
		left, right, noise = segments[3 * trial:3 * trial + 3]
		for channel, impulse in enumerate((left, right)):
			times = (impulse - impulse[0]) * rate / 48000
			starts = times[np.r_[True, np.diff(times) > 40]]
			peak = abs(x[impulse]).max(axis=0)
			print(f"{rate} Hz flag {enabled} input {channel} impulse starts {starts.round().astype(int)} peaks {peak}")
			if enabled:
				# DSP 0801 preset 1, D:C3E7 + 36 words on page 2.
				taps = [0, 339, 483, 1261] if channel else [0, 228, 404, 1428]
				if len(starts) != 4 or np.any(abs(starts - taps) > 10):
					raise ValueError(f"Unexpected reflection times {starts}")
				late = abs(x[impulse[times >= starts[-1]]]).max(axis=0)
				if late[1 - channel] < 2 * late[channel] or times[-1] > taps[-1] + 45:
					raise ValueError(f"Unexpected opposite-channel reflection {late}")
			elif times[-1] > 4 or peak[1 - channel] > 4:
				raise ValueError("Bypass spread the impulse")
		period = 60 * 320 * 48000 / rate
		if abs(noise[-1] - noise[0] - 4 * period) > 0.15 * period:
			raise ValueError("Unexpected noise duration")
		for index in range(4):
			start = noise[0] + round((index + 0.25) * period)
			block = x[start:start + round(period / 2)]
			rms = np.sqrt(np.mean(block ** 2, axis=0))
			corr = (block[:, 0] @ block[:, 1]) / (len(block) * max(np.prod(rms), 1))
			print(f"{rate} Hz flag {enabled} phase {index} RMS {rms.round(1)} correlation {corr:.3f}")
			if rms.max() < 50:
				raise ValueError("Missing signal")
			if enabled:
				if rms.min() < 0.4 * rms.max() or abs(corr) > 0.5:
					raise ValueError("Missing spatial decorrelation")
			elif index < 2:
				if rms[1 - index] > 0.05 * rms[index]:
					raise ValueError("Bypass channel leakage")
			elif abs(corr - (1 if index == 2 else -1)) > 0.01:
				raise ValueError("Bypass changed channel phase")


def check_wired(wav, directory):
	import numpy as np

	log = (directory / "boot.log").read_text(errors="replace")
	if not re.search(r"PhyWAS Headset stereo .*PhyWAS disconnected.*PhyWAS Headset mono ", log, re.S):
		raise ValueError("Missing wired accessory transition")
	if re.findall(r"PhyWAS button (\d)", log) != ["1", "0", "1", "0", "1", "0"]:
		raise ValueError("Unexpected headset button edges")
	if "PhyWAS Music Cable (IHM-100) (code 5b, type 19)" not in log:
		raise ValueError("Missing IHM-100 detection")
	overlay = os.environ.get("BOARD") != "siemens-e71"
	if bool(re.search(r"Mdaif PCM1: [1-9]\d* writes", log)) != overlay:
		raise ValueError("Unexpected DSP overlay activity")
	if log.count("0 silence blocks, close 0") != (9 if overlay else 8) or re.search(r"\b[1-9]\d* silence blocks", log):
		raise ValueError("Unexpected wired underrun or close failure")

	trace = (directory / "emu.log").read_text(errors="replace")
	charger = re.findall(r"READ\[1\] 01: (..) \(PMIC_IRQ_STATUS_1\)", trace)
	if charger[-2:] != ["01", "00"]:
		raise ValueError(f"Missing charger transitions during held insertion {charger}")
	writes = re.findall(r"WRITE\[1\] (43|50|53|55): (..)", trace)
	controls = [value for reg, value in writes if reg == "43" and value != "00"]
	if controls != ["01", "01", "22", "01", "01"]:
		raise ValueError(f"Unexpected stereo controls {controls}")
	mux = "00"
	gains = []
	for reg, value in writes:
		if reg == "55":
			mux = value
		if reg in ("50", "53") and value not in ("39", "B9"):
			gains.append((mux, reg, value))
	speaker = "95" if os.environ.get("BOARD") == "siemens-e71" else "8A"
	expected = [("0C", "53", "9F"), ("0C", "53", "99"), ("0C", "53", "9F"),
		("00", "50", speaker), ("11", "53", "A6"), ("0C", "53", "91"), ("00", "50", speaker),
		("0C", "53", "9F"), ("00", "50", speaker)]
	if gains != expected or mux != "00":
		raise ValueError(f"Unexpected wired gains {gains}, final mux {mux}")

	samples = np.frombuffer(wav, dtype="<i2", offset=44)
	blocks = samples[:len(samples) // 9600 * 9600].reshape(-1, 4800, 2)
	spectrum = np.abs(np.fft.rfft(blocks, axis=1)) / 2400
	mp3 = np.flatnonzero((spectrum[:, 70].min(axis=1) > 10) & (spectrum.max(axis=2).argmax(axis=1) == 70))
	if not 37 <= len(mp3) <= 44 or len(spectrum) - mp3[0] > 45:
		raise ValueError(f"Expected interrupted and restarted 700 Hz MP3 at the end, got {mp3}")
	spectrum = spectrum[:mp3[0]]
	mixed = spectrum[:, [50, 90, 150, 190]].min(axis=(1, 2))
	if np.count_nonzero(mixed > 10) < 4:
		raise ValueError(f"Missing concurrent speaker streams {mixed[-14:]}")
	cable = np.fromfile(directory / "music-cable.wav", dtype="<i2", offset=44)
	cable_blocks = cable[:len(cable) // 9600 * 9600].reshape(-1, 4800, 2)
	cable_spectrum = np.abs(np.fft.rfft(cable_blocks, axis=1)) / 2400
	for index, low in enumerate((100, 120, 140, 160, 180)):
		selected, idle = (cable_spectrum, spectrum) if index == 4 else (spectrum, cable_spectrum)
		tones = selected[:, [low, low + 100]]
		leak = idle[:, [low, low + 100]].max(axis=(1, 2))
		loud = leak > 10
		if np.any(loud & (leak >= idle.max(axis=(1, 2)) * 0.1)) or np.any(loud[1:] & loud[:-1]):
			raise ValueError(f"Wired stage {index} leaked into the other output at level {leak.max():.1f}")
		active = tones[tones.max(axis=(1, 2)) > 10]
		minimum, maximum = (8, 18) if index in (1, 4) else (28, 34)
		if not minimum <= len(active) <= maximum:
			raise ValueError(f"Wired stage {index} played {len(active)} windows")
		level = np.median(active, axis=0)
		if index == 0:
			before = np.median(active[2:7], axis=0)
			after = np.median(active[-7:-2], axis=0)
			for isolated in (before, after):
				if isolated.diagonal().min() < 20 or max(isolated[0, 1], isolated[1, 0]) > 2:
					raise ValueError(f"Stereo channel isolation failed {isolated}")
			if not np.allclose(after.diagonal(), before.diagonal() * 10 ** (9 / 20), rtol=0.05):
				raise ValueError(f"Wired gain change failed {before} to {after}")
			level = np.median(active[13:18], axis=0)
		if index == 1 and (level[0, 0] < 85 or level[0, 1] < 60):
			raise ValueError(f"Missing 1100 Hz EQ boost during widening {level}")
		if index == 4:
			if level.diagonal().min() < 20 or max(level[0, 1], level[1, 0]) > 2:
				raise ValueError(f"Music Cable channel isolation failed {level}")
		elif index < 2:
			if min(level[0, 1], level[1, 0]) < 10 or np.allclose(level[:, 0], level[:, 1], rtol=0.1):
				raise ValueError(f"Missing stereo widening {level}")
		elif level.min() < 20 or not np.allclose(level[:, 0], level[:, 1], rtol=0.02):
			raise ValueError(f"Mono downmix failed {level}")
		print(f"Wired stage {index} windows {len(active)} levels {level.round(1).tolist()}")


def check_session(wav):
	import numpy as np

	samples = np.frombuffer(wav, "<i2", offset=44)
	blocks = samples[:len(samples) // 9600 * 9600].reshape(-1, 4800, 2)
	cursor = 0
	e71 = os.environ.get("BOARD") == "siemens-e71"
	for rate, left, right, ratio, equalizer in [
		(44100, 1000, 2000, 0.5, True),
		(48000, 1500, 2500, 2, True),
		(48000, 1000, 2000, 1, False),
	]:
		if equalizer:
			levels = np.abs(np.fft.rfft(blocks[cursor:cursor + 110], axis=1))[:, 110, 0] / 2400
			peak = levels.max(initial=0)
			states = "".join("b" if x > peak * 0.94 else "a" if peak * 0.45 < x < peak * 0.55 else "-" for x in levels)
			if peak < (16 if e71 else 200) or not re.search(r"a{6,}-{0,2}b{11,}-{0,2}a{11,}", states):
				raise ValueError(f"Missing 1100 Hz EQ boost and bypass at {rate} Hz: {states}")
			print(f"Verified 1100 Hz +6 dB and bypass at {rate} Hz")
		run = 0
		while cursor < len(blocks) and run < 12:
			spectrum = np.abs(np.fft.rfft(blocks[cursor], axis=0)) / 2400
			cursor += 1
			a, b = spectrum[[left // 10, right // 10]]
			if e71:
				a /= e71_speaker_gain(rate, left)
				b /= e71_speaker_gain(rate, right)
			floor = 8 if e71 else 100
			valid = a[0] > max(floor, 10 * b[0]) and b[1] > max(floor, 10 * a[1])
			valid = valid and 0.85 * ratio < a[0] / b[1] < 1.15 * ratio
			run = run + 1 if valid else 0
		if run < 12:
			raise ValueError(f"Missing stereo {left}/{right} Hz at {rate} Hz")
		print(f"Verified stereo {left}/{right} Hz at {rate} Hz with L/R gain {ratio}")
		if equalizer:
			cursor = check_media_volume(blocks, cursor, rate, e71)

	spectrum = np.abs(np.fft.rfft(blocks[cursor:], axis=1)) / 2400
	floor = 14 if e71 else 100
	first = spectrum[:, [75, 175], [0, 1]]
	second = spectrum[:, [125, 225], [0, 1]]
	states = "".join(
		"-" if survivor.min() <= floor else
		"m" if paused.min() > floor else "s" if paused.max() < floor else "t"
		for paused, survivor in zip(first, second)
	)
	if not re.search(r"m{6,}t?s{30,}", states):
		raise ValueError(f"Missing mix or interrupted survivor during pause, mute and EOS {states}")
	print("Verified two stereo clients and continuous survivor through pause, mute and EOS")

	mono = spectrum[:, 80].min(axis=1) > floor
	stereo = (spectrum[:, [110, 210], [0, 1]].min(axis=1) > floor) & (spectrum[:, [110, 210], [1, 0]].max(axis=1) < floor)
	states = "".join("b" if m and s else "m" if m else "s" if s else "-" for m, s in zip(mono, stereo))
	if not re.search(r"b{17,}s{17,}.*b{17,}m{17,}", states):
		raise ValueError(f"Missing mixed rates or interrupted survivor {states}")
	print("Verified 8 kHz mono with 48 kHz stereo in both stop orders")

	cd = (spectrum[:, [137, 237], [0, 1]].min(axis=1) > floor) & (spectrum[:, [137, 237], [1, 0]].max(axis=1) < floor)
	states = "".join("b" if c and s else "c" if c else "s" if s else "-" for c, s in zip(cd, stereo))
	if not re.search(r"b{17,}s{17,}.*b{17,}c{17,}", states):
		raise ValueError(f"Missing mixed stereo rates or interrupted survivor {states}")
	states = "".join("b" if c and m else "m" if m else "-" for c, m in zip(cd, mono))
	if not re.search(r"b{17,}m{17,}", states):
		raise ValueError(f"Missing 8 kHz mono over 44.1 kHz stereo {states}")
	print("Verified 44.1 and 48 kHz stereo in both orders and mono over 44.1 kHz")

	left = spectrum[:, [71, 83, 97, 113], 0].min(axis=1)
	right = spectrum[:, [171, 183, 197, 213], 1].min(axis=1)
	steady = (left > floor) & (right > floor)
	voice = spectrum[:, 50].min(axis=1) > floor
	states = "".join(("v" if m else "s") if active else "-" for m, active in zip(voice, steady))
	if not re.search(r"v{7,}s{23,}", states):
		raise ValueError(f"Missing five-client mix or interrupted stereo clients {states}")
	print("Verified four stereo clients through mono pause, mute and EOS")

	pairs = np.minimum(spectrum[:, [71, 83, 97, 113], 0], spectrum[:, [171, 183, 197, 213], 1])
	present = pairs > np.maximum(floor, pairs.max(axis=1, keepdims=True) / 10)
	membership = present @ [1, 2, 4, 8] + voice * 16
	# Three independent starts can straddle FFT windows. Both original clients must survive.
	states = "".join({8: "a", 12: "b", 31: "v", 15: "s", 14: "t"}.get(mask,
		"+" if (mask & 12) == 12 else "-") for mask in membership)
	if not re.search(r"a{2,}b{3,}[+stv]{0,2}v{7,}s{23,}t{7,}b{3,}a{5,}", states):
		raise ValueError(f"Unexpected source transitions {states}")
	print("Verified one, two, five, two and one audible sources in order")

	primary = spectrum[:, [60, 160], [0, 1]].min(axis=1) > floor
	overlays = np.minimum(spectrum[:, [90, 110, 131], 0], spectrum[:, [190, 210, 231], 1])
	states = ""
	for active, levels in zip(primary, overlays):
		second, peak = np.sort(levels)[-2:]
		if not active:
			states += "-"
		elif peak <= floor:
			states += "a"
		elif second > max(floor, peak / 10):
			states += "?"
		else:
			states += "bcd"[levels.argmax()]
	if not re.search(r"b{10,}a+c{10,}a+d{17,}a{10,}", states):
		raise ValueError(f"PCM1 fallback, cancellation or reuse interrupted the primary {states}")
	print("Verified continuous PCM0 through busy channel fallback, cancellation and restart")
	check_overlay_continuity(blocks)
	if not e71:
		levels = spectrum[:, [110, 210], [0, 1]]
		reference = np.median(levels[mono & stereo], axis=0)
		second = levels[-65:][stereo[-65:]]
		if len(second) < 10:
			raise ValueError("Missing PCM1 gain reference")
		ratio = np.median(second, axis=0) / reference
		if not np.allclose(ratio, 1, atol=0.1):
			raise ValueError(f"PCM1/PCM0 gain mismatch at 1100/2100 Hz: {ratio}")
		print(f"PCM1/PCM0 gain at 1100/2100 Hz: {ratio}")
		check_overlay_sum(blocks, states, reference)


def check_effects(wav):
	import numpy as np

	samples = np.frombuffer(wav, dtype="<i2", offset=44)[::2].astype(float)
	blocks = samples[:len(samples) // 480 * 480].reshape(-1, 480)
	spectrum = abs(np.fft.rfft(blocks, axis=1))[:, [1, 11]] / 240
	active = np.flatnonzero(spectrum[:, 1] > spectrum[:, 1].max() * 0.3)
	groups = np.split(active, np.flatnonzero(np.diff(active) > 40) + 1)
	if len(groups) != 3 or any(len(group) < 160 for group in groups):
		raise ValueError("Expected separate dry, bass boost and room playback")
	dry = groups[0][-1] - 199
	bass, room = groups[1][0], groups[2][0]
	reference = np.median(spectrum[dry + 80:dry + 180], axis=0)
	boost = np.median(spectrum[bass + 80:bass + 180], axis=0)
	ratio = boost / reference
	tails = [blocks[t + 210:t + 228].std() for t in (dry, bass, room)]
	print("Bass gain at 100 and 1100 Hz", ratio, "tail RMS", tails)
	if not np.all(np.isfinite(ratio)) or ratio[0] < 1.6 or ratio[0] < 1.5 * ratio[1]:
		raise ValueError("Missing selective bass boost")
	if room + 280 > len(blocks) or tails[2] < max(10, 4 * max(tails[:2])):
		raise ValueError("Missing room decay")
	if blocks[room + 265:room + 280].std() > tails[2] * 0.8:
		raise ValueError("Reverb tail failed to decay")


def check_eqscope(wav, output, server):
	import numpy as np
	output = re.sub(r"Mdaif: \d+ writes, \d+ ticks, \d+ silence blocks, close -?\d+\n", "", output)
	proxies = re.findall(r"^DevSound interface ([0-9a-f]{8}) available ([01])$", output, re.M)
	available = {uid for uid, value in proxies if value == "1"}
	routing = {"101faf46", "101faf92", "101fafd9", "10200018"}
	effects = {"10203837", "10203836", "10203827"}
	if len(proxies) != 8 or {uid for uid, _ in proxies} != routing | effects | {"10207aa8"}:
		raise ValueError(f"Incomplete E50 interface probe {proxies}")
	if available != routing | effects:
		raise ValueError(f"Unexpected E50 interfaces {proxies}")

	if server == "simba" and output.count("DSP equalizer PCM0 48000 Hz") < 4:
		raise ValueError("Missing mixed PCM0 DSP equalizer")
	runs = output.split("EQ writer ")[1:]
	if len(runs) != 4:
		raise ValueError("Missing EQ trials")
	orders = ["0 interface 0 play 0", "1 interface 0 play 0", "1 interface 1 play 0", "1 interface 0 play 1"]
	bands = [(1, 100, 220, 220), (2, 450, 410, 630), (3, 1100, 1070, 1700),
		(4, 2500, 3000, 4700), (5, 8000, 19300, 24000)]
	for order, run in zip(orders, runs):
		if run.splitlines()[0] != order:
			raise ValueError(f"Missing EQ writer {order}")
		fields = re.findall(r"EQ band (\d+) center (\d+) width (\d+) crossover (\d+)", run)
		if [tuple(map(int, row)) for row in fields] != bands or "EQ limits -1200 1200" not in run:
			raise ValueError(f"Unexpected E50 EQ metadata {run.split('EQ phase')[0]}")
		initial = (0, (1, 0, 0), (1, 0, 0))
		boost = (0, (1, 1, 600), (0, 1, 600))
		if order.startswith("0 "):
			expected = [initial, boost, (-21, (1, 1, 600), (0, 1, -600)),
				(0, (1, 0, 600), (0, 0, -600)), (-21, (1, 0, 600), (0, 1, -600)),
				(0, None, (1, 1, -600)), (0, None, (1, 1, -600)), (0, None, (1, 0, -600))]
		elif "interface 1" in order:
			expected = [initial, (0, (0, 1, -600), (1, 1, -600)), (-21, (0, 1, 600), (1, 1, -600))]
		else:
			expected = [initial, (0, (1, 1, -600), (0, 1, -600)), boost]
		phases = run.split("EQ phase ")[1:]
		if len(phases) != len(expected):
			raise ValueError(f"Incomplete EQ trial {order}")
		for index, phase in enumerate(phases):
			state = {int(i): tuple(map(int, values)) for i, *values in
				re.findall(r"Client (\d+) rights (\d+) enable (\d+) level (-?\d+)", phase)}
			actual = (int(phase.split()[2]), state.get(0), state.get(1))
			if actual != expected[index]:
				raise ValueError(f"EQ writer {order} phase {index} got {actual}, expected {expected[index]}")

	# Both near-band tones must drop together while the upper tones remain audible.
	samples = np.frombuffer(wav, dtype="<i2", offset=44)[::2]
	blocks = samples[:len(samples) // 9600 * 9600].reshape(-1, 9600)
	spectrum = abs(np.fft.rfft(blocks))[:, [176, 188, 376, 388]] / 4800
	# E71 is still ramping in phase 0. Phase 3 disables EQ at 5.4 s.
	start = 30 if os.environ.get("BOARD") == "siemens-e71" else 4
	reference = np.median(spectrum[start:start + 4], axis=0)
	if min(reference) < 100:
		raise ValueError(f"Missing EQ input tones {reference}")
	ratio = spectrum / reference
	target = (0.615, 0.565) if server == "simba" else (0.504, 0.505)
	cut = np.all(abs(ratio[:, :2] - target) < 0.05, axis=1) & np.all(ratio[:, 2:] > 0.75, axis=1)
	intervals = re.findall("1{3,}", "".join("1" if value else "0" for value in cut))
	if len(intervals) != 4:
		raise ValueError(f"Expected four shared EQ cuts, found {intervals}")
	print("Shared EQ, relative amplitudes at 880/940/1880/1940 Hz", np.median(ratio[cut], axis=0).round(3))


def check_streams(wav, output):
	import numpy as np

	trials = re.split(r"^Trial ", output, flags=re.M)[1:]
	counts = [1, 3, 4, 5, 6, 8, 16, 6, 5, 6]
	if len(trials) != len(counts):
		raise ValueError(f"Expected {len(counts)} trials, saw {len(trials)}")
	samples = np.frombuffer(wav, "<i2", offset=44)
	blocks = samples[:len(samples) // 9600 * 9600].reshape(-1, 4800, 2)
	levels = np.empty((len(blocks), 16, 2))
	for i, block in enumerate(blocks):
		levels[i] = np.abs(np.fft.rfft(block, axis=0)[71:222:10]) / 2400
	if not len(levels):
		raise ValueError("Empty streams capture")
	floor = 1
	cursor = 0
	for trial, (log, count) in enumerate(zip(trials, counts)):
		if not log.startswith(f"{trial} {count} "):
			raise ValueError(f"Unexpected trial {log.splitlines()[0]}")
		closes = re.findall(r"Mdaif: \d+ writes, \d+ ticks, (\d+) silence blocks, close (-?\d+)", log)
		if len(closes) != 1 or closes[0][1] != "0":
			raise ValueError(f"Trial {trial} closes {closes}")
		print(f"Trial {trial} silence blocks {closes[0][0]}")
		# Kernel traces can interrupt a serial RDebug line.
		log = re.sub(r"Mdaif: \d+ writes, \d+ ticks, \d+ silence blocks, close 0\n", "", log)
		order = list(range(count))
		if trial == 7:
			order.reverse()
		started = [int(i) for i in re.findall(r"^Started (\d+) ", log, re.M)]
		expected = order + ([5] if trial == 8 else [])
		if started != expected:
			raise ValueError(f"Trial {trial} starts {started}")
		errors = re.findall(r"^PlayError (\d+) (-?\d+) ", log, re.M)
		if trial == 9 and errors == [("4", "-9")]:
			order[4], order[5] = order[5], order[4]
		if sorted((int(i), int(code)) for i, code in errors) != sorted((i, -9) for i in order[5:]):
			raise ValueError(f"Trial {trial} errors {errors}")
		fills = re.findall(r"^Fill (\d+) (\d+) ", log, re.M)
		if sorted((int(i), int(size)) for i, size in fills) != sorted((i, 2048) for i in expected if i not in order[5:]):
			raise ValueError(f"Trial {trial} buffers {fills}")
		done = re.findall(r"^Done (\d+) (-?\d+) (\d+) \d+", log, re.M)
		if [int(i) for i, _, _ in done] != expected[::-1]:
			raise ValueError(f"Trial {trial} missing teardown or wrong order {done}")
		for i, error, blocks in done:
			rejected = int(i) in order[5:]
			if int(error) != (-9 if rejected else 0) or (int(blocks) == 0) != rejected:
				raise ValueError(f"Trial {trial} client {i} ended with {error} after {blocks} buffers")
		groups = [order[:5]]
		if trial == 8:
			if not log.index("Released 0 ") < log.index("Started 5 ") < log.index("Fill 5 "):
				raise ValueError("Replacement started before release")
			groups.append([1, 2, 3, 4, 5])
		for ids in groups:
			unused = sorted(set(range(16)) - set(ids))
			weakest = levels[:, ids, :].min(axis=(1, 2))
			noise = levels[:, unused, :].max(axis=(1, 2))
			good = (weakest > floor) & (weakest > 3 * noise)
			run = 0
			while cursor < len(good) and run < 40:
				run = run + 1 if good[cursor] else 0
				cursor += 1
			if run < 40:
				raise ValueError(f"Trial {trial} missing simultaneous tones for {ids}")
			if trial == 0:
				floor = max(1, np.median(weakest[cursor - run:cursor]) / 10)
			print(f"Trial {trial} clients {ids} verified at {(cursor - run) / 10:.1f} s")


def check_tone_volume(blocks, side):
	import numpy as np

	spectrum = np.abs(np.fft.rfft(blocks, axis=1)) / 240
	music = spectrum[:, [5, 15]]
	base = np.median(music[-200:-20], axis=0)
	if min(base) < 5:
		raise ValueError(f"Missing stereo music on output {side}: {base}")
	stable = np.flatnonzero(np.all(music > base * 0.75, axis=1))
	if len(stable) < 480:
		raise ValueError(f"Short music overlay on output {side}")
	onset = np.flatnonzero(spectrum[:, 10] > spectrum[:, 10].max() * 0.3)
	if not len(onset) or onset[0] < stable[0] + 30:
		raise ValueError(f"No settled carrier before the alert on output {side}")
	start = onset[0]
	for hz, delay in ((1000, 0), (5000, 230)):
		levels = []
		for phase in range(4):
			offset = start + delay + phase * 50 + 15
			window = spectrum[offset:offset + 18]
			if len(window) != 18 or np.max(np.abs(window[:, [5, 15]] / base - 1)) > 0.1:
				raise ValueError(f"Music level changed under {hz} Hz on output {side} phase {phase}")
			levels.append(np.median(window[:, hz // 100]))
		if levels[1] < 10 or not np.allclose(np.array(levels) / levels[1], [0.5, 1, 0, 0.5], atol=0.05):
			raise ValueError(f"Tone gain at {hz} Hz on output {side}: {levels}")
		print(f"Output {side}, {hz} Hz at 5/10/0/5: {np.round(levels, 1)}")


def check_devtone(wav):
	import numpy as np

	expected = [(500, (1000,)), (400, (1400, 1800)), (200, (697, 1209)), (200, (770, 1336)), (200, (941, 1477)), (250, (784,)), (250, (784,)),
		(200, (1200,)), (200, (1200,)), (250, (784,)), (250, (784,)), (65200, (800, 1600))]
	pcm = np.frombuffer(wav, dtype="<i2", offset=44).reshape(-1, 2)
	for side in range(2):
		blocks = pcm[:len(pcm) // 480 * 480, side].reshape(-1, 480)
		energy = np.std(blocks, axis=1)
		active = np.flatnonzero(energy > max(5, energy.max() * 0.1))
		spans = [g for g in np.split(active, np.flatnonzero(np.diff(active) > 1) + 1) if len(g) >= 3]
		if len(spans) >= len(expected):
			end = spans[len(expected) - 1][-1] + 1
			check_tone_volume(blocks[end:], side)
			spans = spans[:len(expected)]
		if len(spans) != len(expected):
			raise ValueError(f"Tone spans on channel {side}: {[len(g) for g in spans]}")
		for index, (span, (duration, frequencies)) in enumerate(zip(spans, expected)):
			if abs(len(span) * 10 - duration) > 25:
				raise ValueError(f"Tone {index} on channel {side} lasted {len(span) * 10} ms")
			if index in (3, 4) and abs((span[0] - spans[index - 1][-1] - 1) * 10 - 100) > 20:
				raise ValueError(f"Missing DTMF gap before tone {index} on channel {side}")
			if index == 6 and abs((span[0] - spans[index - 1][-1] - 1) * 10 - 150) > 30:
				raise ValueError(f"Missing repeat interval before tone {index}")
			tone = blocks[span[2:-2]].ravel()
			window = min(len(tone), 48000)
			for offset in range(0, len(tone), window):
				start = min(offset, len(tone) - window)
				samples = tone[start:start + window].tolist()
				levels = [amplitude(samples, hz) for hz in frequencies]
				if min(levels) < max(5, np.std(samples) * 0.5):
					raise ValueError(f"Tone {index} on channel {side} near sample {start}: {frequencies} levels {levels}")
		print(f"Channel {side} single, dual, DTMF 15# and sequence verified, durations {[len(g) * 10 for g in spans]} ms")


def check_amr(directory, output):
	recording = bytearray(b"#!AMR\n")
	for mode in range(8):
		frames = re.findall(rf"^AMR {mode} ([0-9a-fA-F]+)$", output, re.MULTILINE)
		if len(frames) != 32:
			raise ValueError(f"AMR mode {mode}: expected 32 frames, received {len(frames)}")
		for frame in frames:
			recording.extend(bytes.fromhex(frame))
	path = directory / "mic.amr"
	path.write_bytes(recording)
	pcm = subprocess.check_output(["ffmpeg", "-v", "error", "-xerror", "-i", path, "-f", "s16le", "-"])
	samples = struct.unpack("<40960h", pcm)
	for mode in range(8):
		end = (mode + 1) * 32 * 160
		block = samples[end - 2400:end]
		rms = math.sqrt(sum(x * x for x in block) / len(block))
		tone = amplitude(block, 500, 8000)
		if tone < 20 or tone < rms * 0.7:
			raise ValueError(f"AMR mode {mode}: missing 500 Hz tone, amplitude {tone:.1f}, RMS {rms:.1f}")
		other = amplitude(block, 1000, 8000)
		if other > 0.1 * tone:
			raise ValueError(f"AMR mode {mode}: unexpected 1000 Hz component {other:.1f} against {tone:.1f}")
		print(f"AMR mode {mode}: 32 frames, 500 Hz amplitude {tone:.1f}, RMS {rms:.1f}")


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


def check_midi_tempo(wav, floor):
	raw = struct.unpack_from("<240000h", wav, 44 + 3100 * 192)
	for channel in range(2):
		side = raw[channel::2]
		first = next((i for i in range(80 * 48, 620 * 48)
			if abs(side[i]) > floor and max(map(abs, side[i - 80 * 48:i])) <= floor), None)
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


def check_midi_repeats(wav, floor):
	end = (len(wav) - 44) // 192
	if not 11000 <= end <= 13000:
		raise ValueError("Unexpected MMF MIDI capture duration")
	plain_starts = []
	for offset, window, interval in ((4600, 450, 555), (2510, 160, 500), (1420, 160, 805)):
		start = 44 + (end - offset) * 192
		raw = struct.unpack_from(f"<{(interval + window + 140) * 96}h", wav, start)
		for channel in range(2):
			side = raw[channel::2]
			first = next((i for i in range(5 * 48, window * 48)
				if abs(side[i]) > floor and max(map(abs, side[i - 5 * 48:i])) <= floor), None)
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
				if max(map(abs, gap)) > floor:
					raise ValueError(f"MIDI still audible in repeat gap on channel {channel}")
			print(f"MIDI repeat interval on channel {channel}: {(second - first) / 48:.2f} ms")
	return plain_starts


def e71_speaker_gain(rate, hz):
	# E71 v45 PCM0 speaker, jobs 0D/0E and 08/09. Each section is B1, A1, B2, A2, B0 in signed Q15.
	sections = {
		48000: (
			(0xba02, 0x9237, 0x4d59, 0x7a7a, 0x504c),
			(0x98b2, 0xb692, 0x798e, 0x3711, 0x7fff),
			(0x85ca, 0x85eb, 0x7a36, 0x74af, 0x7a36),
		),
		44100: (
			(0xbbcb, 0x952b, 0x4d04, 0x7a14, 0x5036),
			(0x9cc9, 0xbbb2, 0x78ed, 0x323f, 0x7fff),
			(0x864a, 0x8671, 0x79b6, 0x73bc, 0x79b6),
		),
	}
	z = cmath.exp(-2j * math.pi * hz / rate)
	gain = 1
	for words in sections[rate]:
		b1, a1, b2, a2, b0 = (word if word < 0x8000 else word - 0x10000 for word in words)
		gain *= (b0 + 2 * b1 * z + b2 * z**2) / (32768 + 2 * a1 * z + a2 * z**2)
	if rate != 48000:
		# Linear interpolation into the 48 kHz WAV.
		x = math.pi * hz / rate
		gain *= (math.sin(x) / x)**2
	return abs(gain)


def check_e71_pair(samples, rate, frequencies, minimum, low_pass=False):
	levels = []
	for hz in frequencies:
		gain = e71_speaker_gain(rate, hz)
		if low_pass:
			gain *= abs(0.5 / (1 - 0.75 * cmath.exp(-2j * math.pi * hz / rate)))
		levels.append(amplitude(samples, hz) / gain)
	if min(levels) < minimum or abs(levels[1] / levels[0] - 1) > 0.05:
		raise ValueError(f"E71 speaker response at {frequencies} Hz, filter-corrected levels {levels}")


def check_reopened_filter(samples, starts, e71):
	for trial, rate in enumerate((48000, 44100, 48000)):
		def response(start):
			tones = []
			for channel in range(2):
				step = -2j * math.pi * rate * (channel + 1) / (20 * 48000)
				values = samples[2 * start + channel:2 * (start + 4800):2]
				tones.append(sum(v * cmath.exp(step * i) for i, v in enumerate(values)))
			return tones

		control = trial + 3 if trial < 2 else 0
		for offset in (480, 6240):
			left, right = response(starts[trial + 6] + offset)
			ref_left, ref_right = response(starts[control] + offset)
			for channel, pair in enumerate(((left, ref_left), (right, ref_right))):
				hz = rate * (channel + 1) / 20
				gain = e71_speaker_gain(rate, hz) if e71 else 1
				if min(map(abs, pair)) < 5 * 2400 * gain:
					raise ValueError(f"Missing EQ reopen tone at {hz} Hz")
			gains = left / ref_left, right / ref_right
			# The right tone is an octave higher, so this cancels any common onset offset.
			phase = cmath.phase(gains[1] / gains[0] ** 2)
			error = max(abs(abs(gain) - 1) for gain in gains)
			if abs(phase) > 0.03 or error > 0.02:
				raise ValueError(f"EQ reopen trial {trial} at {rate} Hz, gain error {error:.4f}, stereo phase error {phase:.4f}")
			print(f"EQ reopen trial {trial} at {rate} Hz, offset {offset}, gain error {error:.4f}, stereo phase error {phase:.4f} rad")


def check_drain(wav, short=False):
	e71 = os.environ.get("BOARD") == "siemens-e71"
	# Separate the weaker high tone from the low tone in the E71 mono sum.
	window = [1 - math.cos(2 * math.pi * i / 96) for i in range(96)]

	def block_level(block, hz):
		if e71:
			block = [value * weight for value, weight in zip(block, window)]
		return amplitude(block, hz)

	samples = struct.unpack_from(f"<{(len(wav) - 44) // 2}h", wav, 44)
	starts = []
	rates = (48000, 44100, 48000)
	if not short:
		rates *= 4

	def quiet_from(side, offset):
		for i in range(offset, len(side) - 95, 48):
			if max(map(abs, side[i:i + 96])) < 4:
				return i
		raise ValueError(f"Missing quiet interval after frame {offset}")

	for channel in range(2):
		side = samples[channel::2]
		cursor = 0
		for trial, rate in enumerate(rates):
			route = ("PCM0 only", "Software EQ", "DSP EQ", "PCM1 open")[trial // 3]
			quiet = quiet_from(side, cursor)
			start = next((i for i in range(quiet + 96, len(side)) if abs(side[i]) > 5), None)
			if start is None:
				raise ValueError(f"Missing {rate} Hz drain trial on channel {channel}")
			hz = rate * (channel + 1) / 20
			end = start + round(36 * 320 * 48000 / rate)
			tail = end + 504
			if short:
				# The backend omits idle time between streams. Check the recorded tail up to the next quiet interval.
				tail = quiet_from(side, end + 24) + 96 if trial + 1 < len(rates) else len(side)
			if tail > len(side) or tail < end + 24 + 96:
				raise ValueError(f"Short capture at {rate} Hz on channel {channel}")
			level = amplitude(side[start + 480:start + 1440], hz)
			if channel == 0:
				starts.append(start)
			if e71:
				low_pass = trial in (3, 4, 6, 7)
				check_e71_pair(side[start + 480:start + 1440], rate, (rate / 20, rate / 10), 40, low_pass)
			elif level < 5:
				raise ValueError(f"Missing {hz} Hz reference on channel {channel}")
			for i in range(end - 96, start - 1, -96):
				if block_level(side[i:i + 96], hz) < 0.8 * level:
					raise ValueError(f"Truncated {hz} Hz tone at frame {i} on channel {channel}")
			for i in range(end + 24, tail - 95, 96):
				if block_level(side[i:i + 96], hz) > 0.1 * level:
					raise ValueError(f"Repeated {hz} Hz tone at frame {i} on channel {channel}")
			cursor = tail - 96 if short else tail
			print(f"{route} {rate} Hz channel {channel} tone duration matches 11520 input frames")
	if not short:
		check_reopened_filter(samples, starts, e71)


def check_jtab(wav):
	from jtab_eq import dither, tones, trial

	prefix = struct.unpack_from("<960h", wav, 44)[::2]
	first = next((i - 31 for i, sample in enumerate(prefix) if sample > 50), -1)
	if first < 0:
		raise ValueError("Missing JTab bypass impulse")
	scale = prefix[first + 31] / 4096
	pcm = memoryview(wav)[44 + 4 * first:]
	generator = dither()
	for index, mask in enumerate((0, 7, 31, 63, 63)):
		start = 1200 + index * 900
		quiet = index == 4
		captured = struct.unpack_from("<86400h", pcm, start * 192)
		for channel, expected in enumerate(trial(generator, mask, quiet)):
			error = max(abs(x - y * scale) for x, y in zip(captured[channel::2], expected))
			if error > 3:
				raise ValueError(f"JTab trial {index} channel {channel} diverged by {error:.2f} units")
		noise = math.sqrt(sum(x*x for x in captured[1::2]) / 43200)
		errors = []
		for step, hz in enumerate(tones[1:]):
			offset = 140 + 100 * step
			arm, dsp = [struct.unpack_from("<4800h", pcm, (ms + offset) * 192)[::2] for ms in (300, start)]
			gain = amplitude(dsp, hz) / amplitude(arm, hz)
			errors.append(20 * math.log10(gain * (16 if quiet else 1)))
		print(f"JTab mask {mask}, input {256 if quiet else 4096}, silent channel RMS {noise:.2f}, "
			f"gain errors in dB", *(round(x, 3) for x in errors))


def check_equalizer(wav):
	frames = 45 * 320
	data = struct.unpack_from(f"<{2 * (6 * frames + 480)}h", wav, 44)
	first = next((i for i in range(480) if abs(data[2 * i]) > 50), None)
	if first is None or first < 31:
		raise ValueError("Missing bypass impulse")
	start = first - 31
	levels = data[2 * first:2 * first + 2]
	if levels[0] < 100 or abs(levels[0] - 2 * levels[1]) > 2:
		raise ValueError(f"Incorrect stereo balance {levels}")

	pulses = ([0] * 31 + [1]) * (frames // 32)
	inputs = pulses[:35 * 320] + [1] * (10 * 320)
	response = []
	for i, sample in enumerate(inputs):
		value = 0.5 * sample
		if i >= 1:
			value += 0.25 * inputs[i - 1] + 0.5 * response[i - 1]
		if i >= 2:
			value -= 0.125 * inputs[i - 2] + 0.25 * response[i - 2]
		response.append(value)

	for phase, expected in enumerate((pulses, response, [5/6] * frames, [0] * frames, pulses, pulses)):
		for channel, level in enumerate(levels):
			offset = 2 * (start + phase * frames) + channel
			side = data[offset:offset + 2 * frames:2]
			if phase == 4:
				level /= 4 if channel == 0 else 8
			for i, (actual, target) in enumerate(zip(side, expected)):
				if abs(actual - level * target) > 3:
					raise ValueError(f"EQ phase {phase}, channel {channel}, frame {i}, got {actual}, expected {level * target:.1f}")
		print(f"EQ phase {phase} matched on both channels")
	return levels[0], start


def bass_peaks():
	# DSP 0801 P:E4A5 rounds the scaled input and the accumulated output separately.
	table = [round(4096 * math.sin(i * math.pi / 32)) for i in range(64)]
	x1 = x2 = y1 = y2 = angle = 0
	for frequency in (30, 60, 120):
		step = (frequency << 32) // 48000
		window = []
		for i in range(4800):
			x = (table[(angle >> 26) & 63] * 8224 + 4096) >> 13
			angle += step
			y = (32767*x - 65026*x1 + 32261*x2 + 65280*y1 - 32514*y2 + 16384) >> 15
			x2, x1, y2, y1 = x1, x, y1, y
			if 1920 <= i < 4320:
				window.append(y)
		yield (max(window) - min(window)) / 2


def check_sweep(wav, bypass):
	def peak(start):
		samples = struct.unpack_from("<4800h", wav, 44 + (start + 40) * 192)
		left = samples[::2]
		if max(map(abs, samples[1::2])) > 2:
			raise ValueError(f"EQ leaked into the silent channel at {start} ms")
		return (max(left) - min(left)) / 2

	bass = list(bass_peaks())
	for start, base in [(1800, 30), (2400, 440)]:
		for step in range(3):
			ms = start + step * 100
			reference = peak(ms)
			dsp = peak(ms + 300)
			if min(reference, dsp) < 100:
				raise ValueError(f"Missing EQ sweep at {ms} ms")
			error = 20 * math.log10(dsp / reference)
			print(f"{base << step} Hz: ARM {reference:.1f}, DSP {dsp:.1f}, difference {error:+.3f} dB")
			if base == 30 and abs(dsp - bass[step] * bypass / 4096) > 3:
				raise ValueError("Bass response diverged from DSP fixed-point arithmetic")
			if base == 440 and abs(error) > 0.1:
				raise ValueError("Mid-band response diverged from MDAIF")


def check_residual_eq(wav):
	def left(start, duration):
		samples = struct.unpack_from(f"<{duration * 96}h", wav, 44 + start * 192)
		if max(map(abs, samples[1::2])) > 2:
			raise ValueError(f"Five-band EQ leaked into the right channel at {start} ms")
		return samples[::2]

	reference = left(3010, 80)
	residual = left(3910, 80)
	peak = max(reference)
	error = max(abs(a - b) for a, b in zip(reference, residual))
	if peak < 1000 or abs(max(residual) - peak) > 2 or error > peak * 0.005:
		raise ValueError(f"Five-band impulse mismatch, peak {peak}, maximum error {error}")
	print(f"Five-band impulse peak {peak}, maximum error {error}")
	for i, hz in enumerate((30, 60, 180, 240, 880, 3500, 10000, 16000)):
		start = 3140 + i * 100
		arm = amplitude(left(start, 50), hz)
		split = amplitude(left(start + 900, 50), hz)
		if min(arm, split) < 100:
			raise ValueError(f"Missing five-band tone at {hz} Hz")
		db = 20 * math.log10(split / arm)
		print(f"Five-band {hz} Hz: ARM {arm:.1f}, ARM + DSP {split:.1f}, difference {db:+.3f} dB")
		if abs(db) > 0.1:
			raise ValueError(f"Five-band response diverged at {hz} Hz")


def check_stereo_eq(wav, bypass):
	def samples(start, channel, duration=50, delay=0):
		offset = 44 + start * 192 + delay * 4
		return struct.unpack_from(f"<{duration * 96}h", wav, offset)[channel::2]

	reference = samples(4810, 1, 80)
	if min(reference) > -5 * bypass:
		raise ValueError("Missing negative right EQ impulse")
	for start, delay in ((4810, 0), (5710, 0), (6610, 1)):
		if max(map(abs, samples(start, 0, 80))) > 2:
			raise ValueError("Right EQ impulse leaked into the left channel")
		impulse = samples(start, 1, 80, delay)
		if max(abs(x - y) for x, y in zip(reference, impulse)) > 0.02 * bypass:
			raise ValueError(f"Negative right EQ impulse mismatch at {start} ms")

	for channel, tones in enumerate(((30, 180, 240, 880, 3500, 10000), (10000, 3500, 880, 240, 180, 30))):
		for index, hz in enumerate(tones):
			start = 4940 + 100 * index
			arm = samples(start, channel)
			level = amplitude(arm, hz)
			if level < 1.5 * (channel + 1) * bypass:
				raise ValueError(f"Missing stereo EQ reference on channel {channel} at {hz} Hz")
			for offset, delay in ((900, 0), (1800, 1)):
				split = samples(start + offset, channel, delay=delay)
				error = max(abs(x - y) for x, y in zip(arm, split))
				if error > 0.01 * level:
					raise ValueError(f"Stereo EQ channel {channel}, {start + offset} ms, {hz} Hz, peak error {error}")
		for index, hz in enumerate((240, 3500)):
			start = 5540 + 100 * (channel ^ index)
			arm = samples(start, channel)
			split = samples(start + 900, channel)
			restored = samples(start + 1800, channel, delay=1)
			low, high = min(arm), max(arm)
			if abs(high - 8 * bypass) > 10 or abs(low + 8 * bypass) > 10:
				raise ValueError(f"Expected saturated ARM output at {hz} Hz")
			if min(max(split), -min(split)) < 0.99 * high or amplitude(split, hz) < high:
				raise ValueError(f"Missing full-scale DSP output at {hz} Hz")
			raw = max(abs(x - y) for x, y in zip(arm, split))
			error = max(abs(x - y) for x, y in zip(arm, restored))
			print(f"Stereo EQ channel {channel}, {hz} Hz, full-scale error {raw}, DSP restored error {error}")
			if error > 0.015 * high:
				raise ValueError(f"Stereo EQ exceeded headroom tolerance at {hz} Hz")
		before = samples(150, channel)
		after = samples(7650, channel)
		if max(abs(x - y) for x, y in zip(before, after)) > 3:
			raise ValueError(f"EQ bypass changed after gain restoration on channel {channel}")


def cascade_samples():
	table = [round(4096 * math.sin(i * math.pi / 32)) for i in range(64)]
	stream = [0]*960 + [12000] + [0]*3839
	angle = 0
	for hz in (30, 60, 180, 240, 880, 3500, 10000, 16000):
		for _ in range(4800):
			stream.append(table[(angle >> 26) & 63])
			angle += (hz << 32) // 48000
	for scale, b1, a1, b2, a2, b0 in (
		(16384, -16756, -32640, 16661, 32514, 16852),
		(9235, -28502, -32266, 28196, 31793, 28834),
		(9183, -29912, -30710, 27491, 29091, 32758),
		(8192, -24952, -23794, 23310, 20642, 32760),
		(8192, 5086, 5720, 5376, 11426, 32760),
	):
		x1 = x2 = y1 = y2 = 0
		for i, sample in enumerate(stream):
			x = (sample * scale + 4096) >> 13
			y = (b0*x + 2*b1*x1 + b2*x2 - 2*a1*y1 - a2*y2 + 16384) >> 15
			x2, x1, y2, y1 = x1, x, y1, y
			stream[i] = y
	return stream


def check_cascade(wav, bypass, first):
	frame = first + 7800 * 48
	stream = cascade_samples()
	left = struct.unpack_from(f"<{2 * len(stream)}h", wav, 44 + 4 * frame)[::2]
	peak = max(abs(sample - expected * bypass / 4096) for sample, expected in zip(left, stream))
	if peak > 3:
		raise ValueError(f"Cascade differs from the DSP integer model by {peak:.2f} units")
	print(f"Cascade matched {len(left)} samples within {peak:.2f} units, impulse tail {left[4500]}")
	for channel, reference, start, tones in (
		(0, 3000, 7800, (30, 60, 180, 240, 880, 3500, 10000, 16000)),
		(0, 4800, 8700, (30, 180, 240, 880, 3500, 10000, 240, 3500)),
		(1, 4800, 8700, (10000, 3500, 880, 240, 180, 30, 3500, 240)),
	):
		for index, hz in enumerate(tones):
			offset = 140 + 100 * index
			arm, dsp = [struct.unpack_from("<4800h", wav, 44 + (ms + offset) * 192)[channel::2]
				for ms in (reference, start)]
			level = amplitude(arm, hz)
			actual = amplitude(dsp, hz)
			if min(level, actual) < 100:
				raise ValueError(f"Missing cascade tone at {hz} Hz")
			db = 20 * math.log10(actual / level)
			error = max(abs(x - y) for x, y in zip(arm, dsp)) / max(map(abs, arm))
			if 880 <= hz and index < 6 and abs(db) > 0.1:
				raise ValueError(f"Cascade response diverged at {hz} Hz")
			print(f"Cascade {start} ms ch{channel} {hz} Hz peak error {error:.4f}, gain error {db:+.3f} dB")


def check_wide_eq(wav, first):
	def samples(ms, frames=2400):
		return struct.unpack_from(f"<{2 * frames}h", wav, 44 + 4 * (first + 48 * ms))

	for i in range(3):
		hz = 30 << i
		right = samples(9600 + 100*i, 4800)[1::2]
		leak = max(abs(x) for j, x in enumerate(right) if j % 320 < 160)
		if leak < 100 or any(x for j, x in enumerate(right) if j % 320 >= 160):
			raise ValueError(f"Unexpected job 51 stereo stride at {hz} Hz")
		arm = samples(1840 + 100*i)[::2]
		mono = samples(9940 + 200*i)
		if mono[::2] != mono[1::2] or min(max(arm), max(mono)) < 100:
			raise ValueError(f"Missing duplicated mono bass at {hz} Hz")
		gain = (max(mono) - min(mono)) / (max(arm) - min(arm))
		db = 20 * math.log10(gain)
		print(f"Wide bass {hz} Hz stereo leakage peak {leak}, mono error {db:+.3f} dB")
		if abs(db) > 0.1:
			raise ValueError(f"Wide bass diverged at {hz} Hz")

	impulse = samples(10540, 480)
	if max(impulse) < 1000 or max(map(abs, samples(10620))) > 20:
		raise ValueError("Wide profile impulse missing or excessive residual level")
	for i, hz in enumerate((30, 60, 180, 240, 880, 3500, 10000, 16000)):
		arm = samples(3140 + 100*i)[::2]
		mono = samples(10740 + 200*i)
		target = amplitude(arm, hz)
		level = amplitude(mono[::2], hz)
		if mono[::2] != mono[1::2] or min(target, level) < 100:
			raise ValueError(f"Missing mono profile at {hz} Hz")
		db = 20 * math.log10(level / target)
		print(f"Wide profile {hz} Hz error {db:+.3f} dB")
		if abs(db) > 0.1:
			raise ValueError(f"Wide profile diverged at {hz} Hz")


	impulse = samples(12320, 3200)
	if max(impulse[::2]) < 1000 or max(map(abs, impulse[1::2])) > 2:
		raise ValueError("Stereo wide EQ impulse missing or leaked into the right channel")
	if max(map(abs, impulse[-960:])) > 20:
		raise ValueError("Stereo wide EQ impulse did not decay")
	for i, hz in enumerate((30, 60, 180, 240, 880, 3500, 10000, 16000)):
		arm = samples(3140 + 100*i)[::2]
		for channel, step in enumerate((i, 7 - i)):
			side = samples(12440 + 100*step)[channel::2]
			level = amplitude(side, hz)
			reference = amplitude(arm, hz)
			if min(level, reference) < 100:
				raise ValueError(f"Missing stereo EQ tone at {hz} Hz")
			db = 20 * math.log10(level / reference)
			if abs(db) > 0.1:
				raise ValueError(f"Stereo EQ ch{channel} {hz} Hz error {db:+.3f} dB")
			print(f"Stereo profile ch{channel} {hz} Hz error {db:+.3f} dB")


def stock_pcm1_onset(wav, center):
	start = center - 650 * 48
	data = struct.unpack_from("<72000h", wav, 44 + start * 4)
	difference = [abs(left - right) for left, right in zip(data[::2], data[1::2])]
	peak = max(difference)
	if peak < 40:
		raise ValueError("Missing opposite-polarity PCM1 reference")
	quiet = 0
	for index, value in enumerate(difference):
		if value < 0.05 * peak:
			quiet += 1
		elif quiet >= 100 * 48:
			if value > 0.3 * peak:
				return start + index
		else:
			quiet = 0
	raise ValueError("Missing PCM0-only interval before PCM1 reference")


def check_stock_eq(wav):
	window = [1 - math.cos(2 * math.pi * i / 4800) for i in range(4800)]
	for rate, start in ((48000, 13380), (44100, 16360)):
		phase_frames = 45 * 320 * 48000 / rate
		center = start * 48 + round(5 * phase_frames)
		onset = stock_pcm1_onset(wav, center)
		offset = stock_pcm1_onset(wav, center + 6270 * 48) - onset
		frames = [onset + round((index - 5) * phase_frames) + 100 * 48 for index in range(10)]
		blocks = [struct.unpack_from("<9600h", wav, 44 + frame * 4) for frame in frames]
		control = {i: struct.unpack_from("<9600h", wav, 44 + (frames[i] + offset) * 4) for i in range(6, 10)}
		second = 4800 if rate == 48000 else 1102.5
		mixed_second = rate / (32 if rate == 48000 else 64)
		for source, hz, channels, reference, phases in (
			(0, rate / 20, (0,), 0, (1, 2, 3)),
			(1, second, (1,), 0, (1, 2, 3)),
			(0, rate / 20, (0, 1), 4, (6, 7, 8, 9)),
			(1, mixed_second, (0, 1), 5, (6, 7, 8, 9)),
		):
			step = -2j * math.pi * hz / 48000
			basis = [w * cmath.exp(step * i) for i, w in enumerate(window)]
			for channel in channels:
				side = blocks[reference][channel::2]
				baseline = sum(v * w for v, w in zip(side, basis)) * cmath.exp(step * frames[reference]) / 2400
				if abs(baseline) < 10:
					raise ValueError(f"Missing stock EQ reference at {hz} Hz")
				for phase in phases:
					side = blocks[phase][channel::2]
					tone = sum(v * w for v, w in zip(side, basis)) * cmath.exp(step * frames[phase]) / 2400
					expected = 1
					if source == 0 and phase in (1, 7):
						expected = 0.5
					elif source == 0 and phase in (2, 8):
						expected = cmath.exp(-2j * math.pi * hz / rate)
					ratio = tone / baseline
					if source == 0 and phase >= 6:
						# E71 speaker processing ramps PCM0 even with no EQ updates.
						level = abs(sum(v * w for v, w in zip(control[phase][channel::2], basis))) / 2400
						if level < 10:
							raise ValueError(f"Missing unmodified PCM0 at {rate} Hz")
						ratio *= abs(baseline) / level
					if abs(ratio - expected) > 0.02:
						raise ValueError(f"Stock EQ {rate} Hz, PCM{source}, channel {channel}, phase {phase}, response {ratio}, expected {expected}")
					if phase in (2, 8):
						delay = -cmath.phase(ratio) * rate / (2 * math.pi * hz)
						print(f"Stock EQ {rate} Hz, PCM{source}, channel {channel}, phase {phase}, gain {abs(ratio):.4f}, delay {delay:.3f} frames")
		peak = 0
		for frame in range(frames[6], frames[9] + 4800, 48):
			block = struct.unpack_from("<96h", wav, 44 + frame * 4)
			for channel in range(2):
				level = max(map(abs, block[channel::2]))
				if level < 10:
					raise ValueError(f"Stock EQ dropout on channel {channel} at frame {frame}")
				peak = max(peak, level)
		if peak >= 32767:
			raise ValueError(f"Full-scale EQ mix clipped at {rate} Hz")
		print(f"Stock EQ {rate} Hz full-scale mix peak {peak}, {20 * math.log10(32767 / peak):.1f} dB headroom")


def check_pcm1_duration(wav, active_ms, end, voice_ms, lead_ms):
	for begin in range(active_ms, active_ms - 350, -1):
		block = struct.unpack_from("<96h", wav, 44 + begin * 192)
		if max(map(abs, block[1::2])) < 5:
			break
	else:
		raise ValueError("Missing quiet PCM1 interval before rate trial")
	right = struct.unpack_from(f"<{(end - begin) * 96}h", wav, 44 + begin * 192)[1::2]
	start = next((i for i, sample in enumerate(right) if abs(sample) >= 5), None)
	if start is None:
		raise ValueError("Missing PCM1 signal")
	# Count rising edges above the converter ringing, including the first cycle after silence.
	threshold = max(right) // 8
	crossings = [i for i in range(start + 1, len(right)) if right[i - 1] < threshold <= right[i]]
	voice = [a for a, b in zip(crossings, crossings[1:]) if 35 < b - a < 90]
	expected = voice_ms * 800 // 1000
	if len(voice) != expected:
		raise ValueError(f"PCM1 rendered {len(voice)} of {expected} cycles at 800 Hz")
	# Job 61 delays each input by 220 frames. The guest drains one 48 kHz block and two 8 kHz blocks.
	lead = lead_ms * 48 + 320 + 220 * (6 - 1)
	if abs(voice[0] - start - lead) > 72:
		raise ValueError("Incorrect PCM1 duration before 800 Hz")
	music = [a for a, b in zip(crossings, crossings[1:]) if 8 <= b - a <= 12]
	before = [a for a in music if a < voice[0]]
	after = [a for a in music if a > voice[-1]]
	if abs(len(before) - lead_ms * 48 // 10) > 2:
		raise ValueError(f"Incorrect PCM1 music length before rate change: {len(before)} cycles")
	resume = start + (lead_ms + voice_ms) * 48 + 320 + 2 * 160 * 6
	if not after or abs(after[0] - resume) > 72:
		raise ValueError("Incorrect PCM1 restart after 800 Hz")
	if abs(voice[-1] - voice[0] - (expected - 1) * 60) > 60:
		raise ValueError("Incorrect PCM1 duration at 800 Hz")
	print(f"PCM1 rendered {expected} cycles at 800 Hz before reopening at 48 kHz")


def check_noise_fallback(wav, split, control, rate):
	transition = round((2 * 14400 + 38 * 320) * 48000 / rate)
	trials = [struct.unpack_from("<6400h", wav, 44 + (start + transition - 1600) * 4)
		for start in (split, control)]
	lag = None
	for channel in range(2):
		actual, reference = ([trial[i - 2] + 2 * trial[i] + trial[i + 2]
			for i in range(2 + channel, len(trial) - 2, 2)] for trial in trials)

		if channel:
			# PCM1 starts with an independent phase. Sum samples half a carrier period apart.
			half = (5 if rate == 48000 else 10) * 48000 / rate
			delay = int(half)
			fraction = half - delay
			for samples in (actual, reference):
				for i in range(len(samples) - delay - 1):
					samples[i] += (1 - fraction) * samples[i + delay] + fraction * samples[i + delay + 1]

		def compare(begin, end, lag):
			left = actual[1600 + begin:1600 + end]
			right = reference[1600 + begin + lag:1600 + end + lag]
			x = sum(v*v for v in left)
			y = sum(v*v for v in right)
			cross = sum(a*b for a, b in zip(left, right))
			return cross / math.sqrt(max(1, x*y)), math.sqrt(x / max(1, y))

		if channel == 0:
			lag = max(range(-48, 49), key=lambda offset: compare(-1200, -400, offset)[0])
			if compare(-1200, -400, lag + round(20 * 48000 / rate))[0] > 0.8:
				raise ValueError(f"Missing EQ noise at {rate} Hz")
		shifts = []
		for begin in range(-1200, 1400, 200):
			(a, _), (b, gain), (c, _) = [compare(begin, begin + 200, lag + i) for i in (-1, 0, 1)]
			# Estimate the fractional WAV offset from the three correlation values around the initial lag.
			shift = (c - a) / max(1e-8, 2 * (2*b - a - c))
			if b < 0.95 or abs(gain - 1) > 0.05:
				raise ValueError(f"EQ noise mismatch at {rate} Hz channel {channel}, offset {begin}, match {b:.4f}, gain {gain:.4f}")
			shifts.append(shift)
		drift = max(shifts) - min(shifts)
		if drift > 0.2:
			raise ValueError(f"EQ fallback shifted {drift:.3f} frames at {rate} Hz on channel {channel}")
		print(f"EQ noise fallback {rate} Hz channel {channel}, delay spread {drift:.3f} frames")


def check_profiles(wav):
	end = (len(wav) - 44) // 192
	starts = []
	quiet = 0
	for ms in range(24800, end - 1800):
		raw = struct.unpack_from("<96h", wav, 44 + ms * 192)
		if max(abs(x - y) for x, y in zip(raw[::2], raw[1::2])) < 25:
			quiet += 1
		else:
			if 260 <= quiet <= 360:
				starts.append(ms * 48)
			quiet = 0
	if len(starts) != 4:
		raise ValueError(f"Expected four EQ profile trials, got {starts}")
	window = [1 - math.cos(2 * math.pi * i / 4800) for i in range(4800)]
	for onset, rate in zip(starts, (48000, 44100, 48000, 44100)):
		span = round(6 * 14400 * 48000 / rate) + 9600
		peak = 0
		for frame in range(onset + 480, onset + span, 48):
			samples = struct.unpack_from("<96h", wav, 44 + frame * 4)
			for channel in range(2):
				level = max(map(abs, samples[channel::2]))
				if level < 5 or level >= 32767:
					raise ValueError(f"EQ gap or clipping at frame {frame} on channel {channel}")
				peak = max(peak, level)
		print(f"Profile mix {rate} Hz peak {peak}, {20 * math.log10(32767 / peak):.1f} dB headroom")

	for index, rate in enumerate((48000, 44100)):
		check_noise_fallback(wav, starts[index], starts[index + 2], rate)
		second = rate / (10 if rate == 48000 else 20)
		for channel, frequency, peer in ((0, rate / 20, False), (1, rate / 64, False), (1, second, True)):
			step = -2j * math.pi * frequency / 48000
			basis = [w * cmath.exp(i * step) for i, w in enumerate(window)]
			trials = []
			for onset in (starts[index], starts[index + 2]):
				levels = []
				for phase in range(7):
					frame = onset + round(phase * 14400 * 48000 / rate) + 4800
					samples = struct.unpack_from("<9600h", wav, 44 + frame * 4)[channel::2]
					level = sum(v * w for v, w in zip(samples, basis)) * cmath.exp(step * frame) / 2400
					if abs(level) < 10:
						raise ValueError(f"Missing {frequency} Hz at frame {frame}")
					levels.append(level)
				trials.append(levels)
			split, software = trials
			gains = []
			short = [(1 - math.cos(2 * math.pi * i / 960)) * cmath.exp(i * step) for i in range(960)]
			for onset, levels in zip((starts[index], starts[index + 2]), trials):
				frame = onset + round(14400 * 48000 / rate) + 45 * 48
				samples = struct.unpack_from("<1920h", wav, 44 + frame * 4)[channel::2]
				level = sum(v * w for v, w in zip(samples, short)) * cmath.exp(step * frame) / 480
				gains.append(level / levels[1])
			for gain in gains:
				if peer and abs(gain - 1) > 0.02:
					raise ValueError(f"PCM1 changed during PCM0 attenuation at {rate} Hz")
				if not peer and not 0.45 < abs(gain) < 0.65:
					raise ValueError(f"Missing PCM0 attenuation at {frequency} Hz, ratio {abs(gain):.3f}")
			if abs(gains[0] - gains[1]) > 0.02:
				raise ValueError(f"PCM0 gain update differs from software control at {frequency} Hz")
			if not peer:
				transition = round((4 * 14400 + 9 * 320) * 48000 / rate)
				for offset in (-40, 20):
					tones = []
					for onset in (starts[index], starts[index + 2]):
						frame = onset + transition + offset * 48
						samples = struct.unpack_from("<1920h", wav, 44 + frame * 4)[channel::2]
						tones.append(sum(v * w for v, w in zip(samples, short)) * cmath.exp(step * frame) / 480)
					expected_step = tones[1] / software[0]
					if abs(tones[1]) < 10 or abs(tones[0] / split[0] - expected_step) > 0.02 * abs(expected_step):
						raise ValueError(f"EQ transition mismatch at {frequency} Hz, offset {offset} ms")
					if offset < 0:
						before = abs(tones[0])
					elif abs(tones[0]) < 1.05 * before:
						raise ValueError(f"Missing EQ level step at {frequency} Hz")
			# Linear five-band response including one frame of delay at Fs/20 and Fs/64.
			angles = ((-0.55892, -0.10335), (0.02469, -0.24195))[channel]
			for phase, (actual, reference) in enumerate(zip(split, software), 1):
				active = not peer and phase in (2, 3, 5, 6)
				expected = angles[0 if phase in (2, 5) else 1] if active else 0
				full = active and phase in (5, 6)
				# Full-scale MDAIF clips its internal states before the output saturates.
				control = cmath.phase(reference / software[0])
				if abs(control - expected) > (0.04 if full else 0.02):
					raise ValueError(f"Software EQ phase error {control - expected:.4f} at {frequency} Hz in phase {phase}")
				error = cmath.phase(actual / split[0]) - (control if full else expected)
				if abs(error) > (0.005 if full else 0.02):
					raise ValueError(f"Profile phase error {error:.4f} at {frequency} Hz in phase {phase}")
				db = 20 * math.log10(abs(actual / reference))
				if abs(db) > 0.1:
					raise ValueError(f"Profile gain error {db:+.3f} dB at {frequency} Hz in phase {phase}")
				if peer and abs(actual / split[0] - 1) > 0.02:
					raise ValueError(f"PCM1 changed during profile switch at {rate} Hz in phase {phase}")
				if active:
					print(f"Profile phase {phase}, {frequency} Hz, gain error {db:+.3f} dB, phase error {error:+.4f} rad")


def check_eq_rate_change(wav):
	end = (len(wav) - 44) // 192
	if not 36500 < end < 37900:
		raise ValueError("Missing PCM1 rate change trial")
	basis = [cmath.exp(-2j * math.pi * i / 20) for i in range(240)]

	def carrier(ms):
		left = struct.unpack_from("<480h", wav, 44 + (end + ms) * 192)[::2]
		return sum(x * w for x, w in zip(left, basis)) / 120

	reference = carrier(-1620)
	if abs(reference) < 10:
		raise ValueError("Missing PCM0 before EQ rate change")
	expected = cmath.exp(-2j * math.pi / 20)
	for ms in range(-1340, -460, 5):
		if abs(carrier(ms) / reference - expected) > 0.04:
			raise ValueError(f"PCM0 discontinuity during PCM1 rate change at {end + ms} ms")
	if abs(carrier(-135) / reference - 1) > 0.04:
		raise ValueError("PCM0 failed to return to bypass after PCM1 rate change")
	for ms, hz, other in ((-1360, 4800, 800), (-980, 800, 4800), (-530, 4800, 800)):
		right = struct.unpack_from("<4800h", wav, 44 + (end + ms) * 192)[1::2]
		level = amplitude(right, hz)
		if level < 10 or amplitude(right, other) > 0.05 * level:
			raise ValueError(f"Expected PCM1 at {hz} Hz at {end + ms} ms")
	check_pcm1_duration(wav, end - 1550, end - 300, 600, 600)
	print("PCM0 kept its one-frame EQ delay through both PCM1 rate changes")


def check_wav_overlay(wav, start, hz):
	from statistics import median

	window = [1 - math.cos(2 * math.pi * i / 960) for i in range(960)]
	for channel in range(2):
		levels = []
		for ms in range(start - 50, start + 300, 5):
			block = struct.unpack_from("<1920h", wav, 44 + ms * 192)[channel::2]
			side = [v * w for v, w in zip(block, window)]
			levels.append((amplitude(side, hz), amplitude(side, 1000)))
		peak = max(tone for tone, music in levels)
		hits = [i for i, (tone, music) in enumerate(levels) if tone > max(10, peak / 2) and music > 100]
		if not 200 <= len(hits) * 5 <= 220 or hits[-1] - hits[0] + 1 != len(hits):
			raise ValueError(f"Expected continuous 210 ms WAV at {hz} Hz on channel {channel}, got {len(hits) * 5} ms")
		ratio = median(levels[i][0] / levels[i][1] for i in hits)
		if not 0.5 <= ratio <= 0.9:
			raise ValueError(f"Unexpected mono alert/music ratio {ratio:.3f} at {hz} Hz on channel {channel}")


def check_mp3_duration(wav, start, hz, carrier, level, window):
	duration = 1000 if hz == 1400 else 2000
	for ms in range(100, duration + 101, 100):
		if ms == duration:
			continue
		block = struct.unpack_from("<4800h", wav, 44 + (start + ms) * 192)
		for channel in range(2):
			side = [v * w for v, w in zip(block[channel::2], window)]
			if (amplitude(side, hz) > level / 2) != (ms < duration):
				raise ValueError(f"Unexpected {hz} Hz level at {start + ms} ms on channel {channel}")
			if carrier and ms < duration and amplitude(side, carrier) < 10:
				raise ValueError(f"Missing {carrier} Hz carrier at {start + ms} ms on channel {channel}")


def check_position(wav, log, rate):
	import numpy as np

	tick = int(re.search(r"Tick period (\d+)", log)[1]) / 1000
	plays = re.findall(r"Play (\d+) (\d+)(.*?)Done (\d+)", log, re.S)
	if [p[0] for p in plays] != list("01234"):
		raise ValueError("Missing position test playback")
	failures = []
	for index, start, events, end in plays:
		print(f"Play {index} completed after {(int(end) - int(start)) * tick:.0f} ms")
		if index not in ("0", "1"):
			continue
		samples = [(int(t), int(us) / 1000, int(hz)) for t, us, hz in re.findall(r"Sample (\d+) (-?\d+) (-?\d+)", events)]
		if len(samples) < (20 if index == "0" else 9) or any(hz != rate for _, _, hz in samples[:-1]):
			raise ValueError(f"Unexpected position samples {samples}")
		if abs(samples[0][1] - (samples[0][0] - int(start)) * tick) > 300:
			failures.append(f"incorrect initial position on play {index}")
		if index == "1":
			before, after, position = map(int, re.search(r"Seek (\d+) (\d+) (-?\d+)", events).groups())
			seek = (before - int(start)) * tick
			print(f"Seek at {seek:.0f} ms, call took {(after - before) * tick:.0f} ms, read back {position} us")
			if (after - before) * tick > 300:
				failures.append("blocking seek")
			if abs(position - 17000000) > 200000:
				failures.append("incorrect immediate seek position")
			samples = samples[5:]
		elapsed = (samples[-1][0] - samples[0][0]) * tick
		progress = samples[-1][1] - samples[0][1]
		print(f"Position advanced {progress:.1f} ms over {elapsed:.0f} ms")
		drift = [pos - samples[0][1] - (time - samples[0][0]) * tick for time, pos, _ in samples]
		if max(map(abs, drift)) > 200 or any(b[1] < a[1] for a, b in zip(samples, samples[1:])):
			failures.append(f"position drift on play {index}")
		if index == "1" and abs(samples[0][1] - 17000 - (samples[0][0] - after) * tick) > 300:
			failures.append("incorrect seek base")

	paused, at, resumed, later = map(int, re.search(r"Pause (\d+) (-?\d+).*?Resume (\d+) (-?\d+)", plays[4][2], re.S).groups())
	print(f"Paused for {(resumed - paused) * tick:.0f} ms at {at} us, resumed at {later} us")
	if at != later or not 0 < at < 2000000:
		failures.append("paused position")

	def dominant_hz(blocks):
		size = blocks.shape[1]
		step = 48000 // size
		spectrum = abs(np.fft.rfft(blocks))
		spectrum[:, :400 // step] = 0
		hz = spectrum.argmax(axis=1) * step
		hz[spectrum.max(axis=1) < size * 10] = 0
		return hz

	pcm = np.frombuffer(wav, dtype="<i2", offset=44).reshape(-1, 2)
	for channel in range(2):
		blocks = pcm[:len(pcm) // 480 * 480, channel].reshape(-1, 480)
		hz = dominant_hz(blocks)
		# Ignore isolated switching transients when locating track boundaries.
		sound = hz != 0
		active = np.flatnonzero(sound & (np.r_[False, sound[:-1]] | np.r_[sound[1:], False]))
		# Capture stops with the output device. A reopened MP3 can have
		# less than 200 ms of silence even across separate Play calls.
		gaps = np.diff(active)
		# The DAC may omit most of the gap between a closing and opening tone.
		# Up to two 10 ms switching windows can border the silent gap.
		closing = np.isin(hz[np.maximum(active[:-1] - 2, 0)], (2600, 2800))
		opening = np.isin(hz[np.minimum(active[1:] + 2, len(hz) - 1)], (500, 1000))
		groups = np.split(active, np.flatnonzero((gaps > 8) | ((gaps > 1) & closing & opening)) + 1)
		spans = [(g[0], g[-1] + 1) for g in groups if len(g) >= 30]
		if len(spans) >= 6 and spans[1][1] - spans[1][0] < 900:
			# Preserve the entire stop/restart gap in the seek measurement.
			spans[1:3] = [(spans[1][0], spans[2][1])]
		# The DAC can stop capturing throughout Pause. Keep both halves
		# together and reject a replay of the opening anywhere after it.
		if len(spans) == 6:
			spans[4:] = [(spans[4][0], spans[5][1])]
		tracks = [hz[start:end] for start, end in spans]
		if len(tracks) != 5 or len(tracks[0]) < 2380 or min(map(len, tracks[2:4])) < 180:
			raise ValueError(f"Missing tracks on channel {channel}: {[len(t) for t in tracks]}")
		control, jumped, tail, padded, resumed = tracks
		for name, track in (("control", control), ("tail", tail), ("padded", padded)):
			missing = np.flatnonzero(track == 0)
			if len(missing):
				failures.append(f"gap in {name} at {missing[0] * 10} ms on channel {channel}")
		played = np.count_nonzero(resumed)
		if resumed[5] != 1000 or np.any(resumed[12:] == 1000) or abs(played - np.count_nonzero(padded)) > 10:
			failures.append(f"incorrect resume on channel {channel}")
		for second in range(24):
			if control[second * 100 + 50] != 500 + second * 100:
				raise ValueError(f"Missing control marker at {second} s")
		target = np.flatnonzero(control == 3200)
		if len(target) < 8 or abs(target[0] - 1700) > 3:
			failures.append(f"invalid 17 s control marker on channel {channel}")
		new = (jumped >= 2200) & (jumped <= 3200)
		arrival = np.flatnonzero(new[:-2] & new[1:-1] & new[2:])
		if not len(arrival):
			raise ValueError("Missing second 17 and all later markers")
		offset = arrival[0]
		delay = offset * 10 - seek
		control_ms = target[0] * 10 if len(target) else None
		print(f"Channel {channel} control marker {control_ms} ms, jump at {offset * 10} ms, relative delay {delay:.0f} ms")
		if abs(delay) > 300:
			failures.append(f"late seek on channel {channel}")
		if np.count_nonzero(jumped[offset:offset + 10] == 3200) < 5:
			failures.append(f"missing seek target on channel {channel}")
		if np.any(~new[offset + 2:-2]) or np.count_nonzero(jumped == 2800) < 90:
			failures.append(f"stale or incomplete audio after seek on channel {channel}")
		durations = []
		for index, track in enumerate((tail, padded), 2):
			if track[5] != 1000 or track[100] != 1800:
				raise ValueError("Missing tail fixture markers")
			# Measure the 100 ms marker in 5 ms windows to resolve the 10 ms tolerance.
			segment = blocks[spans[index][0]:spans[index + 1][0]]
			marker = np.flatnonzero(dominant_hz(segment.reshape(-1, 240)) == 2600)
			durations.append(len(marker) * 5)
			if np.any(np.diff(marker) != 1):
				failures.append(f"discontinuous tail on channel {channel}")
		actual, reference = durations
		print(f"Channel {channel} final marker {actual} ms, padded {reference} ms")
		if abs(reference - 100) > 10 or abs(reference - actual) > 10 or abs(actual - 100) > 10:
			failures.append(f"truncated tail on channel {channel}")
	if failures:
		raise ValueError(", ".join(failures))


def check_presets(wav):
	# RM-170 repository 10203833, keys 0x32..0x3c, in dB.
	centers = (100, 450, 1100, 2500, 8000)
	presets = (
		(2, 2, 1, 0, -3), (9, -3, 0, 0, 0), (6, 1, -1, 6, 3),
		(5, 2, 0, 2, 5), (4, -2, 0, 2, 4), (3, 0, 5, 3, 1),
	)

	def levels(ms):
		side = struct.unpack_from("<19200h", wav, 44 + ms * 192)[1::2]
		return [amplitude(side, hz) for hz in centers]

	end = (len(wav) - 44) // 192
	for start in range(max(0, end - 8500), end - 6000, 50):
		if min(levels(start)[1:]) > 15:
			break
	else:
		raise ValueError("Missing MP3 preset probe")
	base = levels(start + 450)
	for i, gains in enumerate(presets):
		actual = levels(start + 1300 + 800 * i)
		errors = []
		for hz, ref, level in zip(centers, base, actual):
			response = 1
			for center, gain in zip(centers, gains):
				ratio = math.tan(math.pi * hz / 44100) / math.tan(math.pi * center / 44100)
				response += (10 ** (gain / 20) - 1) / (1 + 1j * (ratio - 1 / ratio))
			if min(ref, level) < 1:
				raise ValueError(f"Missing {hz} Hz for preset {i}")
			errors.append(20 * math.log10(level / (ref * abs(response))))
		# The speaker limiter changes all five levels together.
		spread = max(errors) - min(errors)
		if spread > 1.2:
			raise ValueError(f"Preset {i} response errors in dB {errors}")
		print(f"Preset {i} relative response error {spread:.2f} dB")


def check_capture(wav, mode, control=None):
	if (wav[:4] != b"RIFF" or wav[8:16] != b"WAVEfmt " or wav[36:40] != b"data"
			or struct.unpack_from("<HHIIHH", wav, 20) != (1, 2, 48000, 192000, 4, 16)):
		raise ValueError("Expected 48 kHz stereo S16LE capture")
	if mode == "position":
		return check_position(wav, *control)
	elif mode == "native":
		window = [1 - math.cos(2 * math.pi * i / 2400) for i in range(2400)]
		start = 0
		notes = []
		for hz, carrier in (
			(440, 1000), (659, 1000), (1200, 1000), (1600, 1000), (1320, 0), (1320, 1000),
			(1800, 0), (1400, 1000), (1800, 1000), (1400, 1800),
		):
			minimum = 100 if hz == 1320 else 10
			hits = 0
			while 44 + (start + 50) * 192 <= len(wav):
				block = struct.unpack_from("<4800h", wav, 44 + start * 192)[1::2]
				side = [v * w for v, w in zip(block, window)]
				music = amplitude(side, carrier or 1000)
				alert = amplitude(side, hz)
				detuned = amplitude(side, hz * 44100 / 48000)
				threshold = 100 if carrier == 1000 else 10
				carrier_ok = music > threshold if carrier else music < 10
				hits = hits + 1 if carrier_ok and alert > max(minimum, 3 * detuned) else 0
				start += 10
				if hits == 5:
					onset = start - hits * 10
					if hz in (1200, 1600):
						check_wav_overlay(wav, onset, hz)
					if hz in (1400, 1800):
						check_mp3_duration(wav, onset, hz, carrier, alert, window)
					print(f"At {start} ms: {carrier or 1000} Hz {music:.1f}, {hz} Hz {alert:.1f}")
					if hz < 1000:
						notes.append(start)
					break
			else:
				raise ValueError(f"Missing expected {hz} Hz playback")
		if abs(notes[1] - notes[0] - 500) > 20:
			raise ValueError(f"Expected 500 ms between MIDI notes, got {notes}")
		return
	if mode == "jtab":
		check_jtab(wav)
		return
	if mode == "equalizer":
		bypass, first = check_equalizer(wav)
		check_sweep(wav, bypass)
		check_residual_eq(wav)
		check_stereo_eq(wav, bypass)
		check_cascade(wav, bypass, first)
		check_wide_eq(wav, first)
		check_stock_eq(wav)
		check_profiles(wav)
		check_eq_rate_change(wav)
		return
	if mode in ("drain", "drain-short"):
		check_drain(wav, mode == "drain-short")
		return
	if mode == "smf":
		# GM violin has a strong third harmonic throughout the balance change.
		for start in (80, 455, (len(wav) - 44) // 192 - 105):
			check_tones(wav, start, (1320,))
		return
	if mode == "mmf":
		# The E71 filter tail reaches -7 to +6 in both silent repeat gaps.
		floor = 7 if os.environ.get("BOARD") == "siemens-e71" else 5
		check_midi_tempo(wav, floor)
		check_midi_messages(wav)
		plain_starts = check_midi_repeats(wav, floor)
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
		check_shared(wav, control)
	elif mode == "tails":
		check_tails(wav)
	elif mode == "pulses":
		check_pulse_overlay(wav)
	elif mode == "oscillators":
		check_tones(wav, 120, (697, 1209, 2600))
		check_tones(wav, 420, (2600,))
		samples = struct.unpack_from("<9600h", wav, 44 + 420 * 192)
		for channel in range(2):
			side = samples[channel::2]
			if max(amplitude(side, hz) for hz in (697, 1209)) > amplitude(side, 2600) / 20:
				raise ValueError("Old oscillators still playing after the transition")
		check_tones(wav, 1020, (770, 2000, 1336))
		check_tone_overlay(wav, control)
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
		check_mixer(wav, control)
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


def check_shared(wav, control):
	check_midi_range(wav)
	# Two extra 20 ms writes prime the replacement stream before the timed interval.
	replacement_extension = 40
	end = (len(wav) - 44) // 192 - replacement_extension
	window = [1 - math.cos(2 * math.pi * i / 1920) for i in range(1920)]
	for channel in range(2):
		consecutive = 0
		overlap = 0
		for ms in range(end - 3350, end - 2450, 10):
			side = struct.unpack_from("<1920h", wav, 44 + ms * 192)[channel::2]
			level = amplitude(side, 44100 / 16)
			if level <= 10 or amplitude(side, 3000) >= level / 4:
				consecutive = 0
				overlap = 0
				continue
			consecutive += 1
			if consecutive >= 4:
				samples = struct.unpack_from("<3840h", wav, 44 + (ms - 30) * 192)[channel::2]
				tone = [v * w for v, w in zip(samples, window)]
				if amplitude(tone, 440) > max(5, 2 * amplitude(tone, 440 * 44100 / 48000)):
					overlap += 1
			if consecutive >= 11 and overlap >= 3:
				break
		else:
			raise ValueError(f"Missing concurrent A4 and continuous 44.1 kHz PCM on channel {channel}")
	print("A4 played at native pitch over continuous 44.1 kHz PCM")
	for start in (350, end - 2240):
		for ms in range(start, start + 600, 4):
			samples = struct.unpack_from("<384h", wav, 44 + ms * 192)
			for channel in range(2):
				if amplitude(samples[channel::2], 3000) < 100:
					raise ValueError(f"PCM dropout across standby at {ms} ms on channel {channel}")
	for order, starts in [("PCM first", (240, 340, 720)), ("MIDI first", (end - 2260, end - 2160, end - 1740))]:
		for channel in range(2):
			levels = []
			for ms in starts:
				side = struct.unpack_from("<3840h", wav, 44 + ms * 192)[channel::2]
				levels.append(amplitude([v * w for v, w in zip(side, window)], 3000))
			before, filtered, restored = levels
			if not 0.35 * before < filtered < 0.7 * before or abs(restored - before) > 0.05 * before:
				raise ValueError(f"{order}: incorrect live EQ on channel {channel}: {levels}")
		print(f"{order}: 3 kHz EQ gain {filtered / before:.3f}, bypass restored")

	control_end = (len(control) - 44) // 192 - replacement_extension
	for start, reference in [(350, 350), (end - 2150, control_end - 2150)]:
		active = struct.unpack_from("<9600h", wav, 44 + start * 192)
		bypass = struct.unpack_from("<9600h", control, 44 + reference * 192)
		for channel in range(2):
			media = amplitude(active[channel::2], 3000)
			unfiltered = amplitude(bypass[channel::2], 3000)
			if not 0.35 * unfiltered < media < 0.7 * unfiltered:
				raise ValueError(f"Missing EQ contrast at {start} ms on channel {channel}: {unfiltered:.1f} -> {media:.1f}")
			level = amplitude(active[channel::2], 440)
			expected = amplitude(bypass[channel::2], 440)
			if expected <= 5 or abs(level - expected) > 0.1 * expected:
				raise ValueError(f"Media EQ changed MIDI at {start} ms on channel {channel}: {expected:.1f} -> {level:.1f}")

	windows = [
		(350, True, True), (600, False, True), (950, True, True), (1350, True, False),
		(1540, True, True), (1700, False, True), (1900, False, True),
		(end - 2240, True, True), (end - 1930, False, True), (end - 1490, True, True), (end - 1050, False, True),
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

	for offset in (300, 200):
		samples = struct.unpack_from("<9600h", wav, 44 + (end - offset) * 192)
		for channel in range(2):
			side = samples[channel::2]
			levels = [amplitude(side, hz) for hz in (2000, 4000)]
			other = amplitude(side, 3000)
			if min(levels) < 10 or amplitude(side, 6000) > min(levels) / 10:
				raise ValueError(f"Missing or distorted mix on channel {channel} at {end - offset} ms: {levels}")
			if other > 10:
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
		first = next_tune(810, 920)
		notes = [(first + offset, 425) for offset in range(10, 190, 20)]
		notes.extend([(avkon + 30, 587), (avkon + 220, 880), (avkon + 280, 784),
			(avkon + 340, 880), (avkon + 410, 1175), (repeat + 40, 425),
			(repeat + 250, 425), (repeat + 450, 880), (repeat + 580, 880)])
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
		if os.environ.get("BOARD") == "siemens-e71":
			check_e71_pair(samples, 48000, (440, 5000), 50)
		elif min(levels) < max(50, 0.5 * max(levels)):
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


def check_native_speaker_response(wav, end):
	# These are end-to-end speaker measurements with factory ASP settings, not EQ coefficients.
	bass = 0.662 if os.environ.get("BOARD") == "siemens-e71" else 0.436
	bands = ((1, bass, 0.06), (5, 1.356, 0.04), (20, 0.564, 0.015), (78, 1.455, 0.02), (305, 0.518, 0.012))
	window = [1 - math.cos(2 * math.pi * i / 9600) for i in range(9600)]
	for channel in range(2):
		levels = []
		for ms in (end - 850, end - 350):
			raw = struct.unpack_from("<19200h", wav, 44 + ms * 192)
			levels.append([v * w for v, w in zip(raw[channel::2], window)])
		for cycles, expected, tolerance in bands:
			hz = cycles * 44100 / 960
			plain, filtered = (amplitude(side, hz) for side in levels)
			if plain < 2 or abs(filtered / plain - expected) > tolerance:
				raise ValueError(f"Native speaker response at {hz} Hz on channel {channel}: {plain:.2f} to {filtered:.2f}")
			print(f"Native speaker after factory processing, channel {channel}: {hz:.2f} Hz {20 * math.log10(filtered / plain):+.2f} dB")


def check_mixer(wav, control):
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
	window = [1 - math.cos(2 * math.pi * i / 2400) for i in range(2400)]
	onsets = []
	last = -100
	check_native_speaker_response(wav, end)
	eq_start = end - 1000
	for ms in range(2200, eq_start, 5):
		samples = struct.unpack_from("<4800h", wav, 44 + ms * 192)
		left = [x * w for x, w in zip(samples[::2], window)]
		media = max(amplitude(left, 1000), amplitude(left, 44100 / 48))
		if min(amplitude(left, 697), amplitude(left, 1209)) > max(10, 0.03 * media):
			# A switching edge can excite both bins in one 50 ms window.
			if ms - last > 5:
				first = ms
			if ms - first == 50 and (not onsets or first + 25 - onsets[-1] > 100):
				onsets.append(first + 25)
			last = ms
	if len(onsets) < 4:
		raise ValueError(f"Missing DTMF onsets: {onsets}")
	mixer_start, repeat, native = onsets[-3:]
	second = repeat - mixer_start
	check_tones(wav, mixer_start - 630, (697, 1000, 1209))
	check_dtmf_sequence(wav, mixer_start)
	for onset in (mixer_start, repeat):
		check_click(wav, onset + 130, onset + 300, 1000)
	carrier = 44100 / 48
	check_click(wav, native + 140, native + 320, carrier)
	native_window = [1 - math.cos(2 * math.pi * i / 3840) for i in range(3840)]
	for offset, expected in ((80, (697, 1209)), (365, (852, 1477)), (580, ())):
		samples = struct.unpack_from("<7680h", wav, 44 + (native + offset) * 192)
		for channel in range(2):
			side = [v * w for v, w in zip(samples[channel::2], native_window)]
			for hz in (carrier, 697, 1209, 852, 1477):
				level = amplitude(side, hz)
				if (level > 10) != (hz == carrier or hz in expected):
					raise ValueError(f"Unexpected native {hz} Hz level {level:.1f} at {native + offset} ms on channel {channel}")
	print("DTMF and KeyClick over native 44.1 kHz PCM")
	window_10ms = [1 - math.cos(2 * math.pi * i / 480) for i in range(480)]
	for channel in range(2):
		levels = []
		for ms in range(native + 650, eq_start):
			samples = struct.unpack_from("<960h", wav, 44 + ms * 192)
			side = [v * w for v, w in zip(samples[channel::2], window_10ms)]
			levels.append(amplitude(side, 5000))
		peak = max(levels, default=0)
		if peak < 10:
			raise ValueError(f"Missing software tone on channel {channel}")
		active = [i for i, level in enumerate(levels) if level > peak / 2]
		if not 149 <= len(active) <= 153 or active[-1] - active[0] + 1 != len(active):
			raise ValueError(f"Discontinuous or mistimed software tone on channel {channel}, {len(active)} ms")
		center = native + 650 + active[0] + 35
		samples = struct.unpack_from("<7680h", wav, 44 + center * 192)
		side = [v * w for v, w in zip(samples[channel::2], native_window)]
		if amplitude(side, carrier) < 10 or amplitude(side, 5000) < peak / 2:
			raise ValueError(f"Incorrect PCM or software tone pitch on channel {channel}")
		print(f"Native software tone on channel {channel}, 5000 Hz for {len(active)} ms")
	reference = {}
	for offset, expected in [
		(80, (1000, 697, 1209)),
		(360, (1000, 852, 1477)),
		(520, (1000,)),
		(second + 80, (1000, 697, 1209)),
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
				if hz != 1000:
					continue
				if offset < second:
					reference[channel, offset] = level
					continue
				ratio = level / reference[channel, offset - second]
				if control is not None:
					# Compare the same point in the retained E71 gain ramp.
					raw = struct.unpack_from("<4800h", control, 44 + (mixer_start + offset) * 192)
					neutral = amplitude([v * w for v, w in zip(raw[channel::2], window)], hz)
					if neutral < 10:
						raise ValueError("Missing PCM0 mixer control")
					ratio = level / neutral
				if not 0.18 < ratio < 0.42:
					raise ValueError(f"PCM0 EQ ratio {ratio:.3f} at {mixer_start + offset} ms on channel {channel}")
		print(f"{mixer_start + offset} ms: {expected} Hz on both channels")


def check_pulse_overlay(wav):
	start = (len(wav) - 44) // 192 - 3600
	if start < 0:
		raise ValueError("Incomplete pulse capture")
	trials = [(100, 0), (400, 997), (700, 997), (1000, 2063), (2800, 0), (3400, 2063)]
	overload = []
	for offset, hz in trials:
		raw = struct.unpack_from("<9600h", wav, 44 + (start + offset) * 192)
		tone = [(x + y) / 2 for x, y in zip(raw[::2], raw[1::2])]
		pcm = [(x - y) / 2 for x, y in zip(raw[::2], raw[1::2])]
		if amplitude(pcm, 750) < 100:
			raise ValueError(f"Missing 750 Hz pulse train at {start + offset} ms")
		if hz and amplitude(tone, hz) < 100:
			raise ValueError(f"Missing {hz} Hz overlay at {start + offset} ms")
		if not hz and max(amplitude(tone, f) for f in (997, 2063)) > 10:
			raise ValueError(f"Unexpected tone in PCM control at {start + offset} ms")
		near = sum(abs(v) >= 32760 for v in raw)
		print(f"{start + offset} ms: overlay {hz} Hz, peak {max(map(abs, raw))}, {near} samples within 8 counts of full scale")
		if near >= 75:
			overload.append(start + offset)
	if overload:
		raise ValueError(f"Repeated near-full-scale pulse samples at {overload} ms")


def check_tone_overlay(wav, control):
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
				if phase == 1:
					reference = quiet
					if control is not None:
						raw = struct.unpack_from("<9600h", control, 44 + start * 192)[channel::2]
						plain = [v * w for v, w in zip(raw, window)]
						reference = amplitude(plain, carrier)
						if max(amplitude(plain, hz) for hz in (697, 1209, 1633)) > 2:
							raise ValueError("Unexpected tones in PCM control")
					if abs(level - reference) > 0.05 * reference:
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
		if control is not None:
			for ms, level in zip(starts[2:], (low, high)):
				raw = struct.unpack_from("<9600h", control, 44 + ms * 192)
				plain = [(a + b) * w / 2 for a, b, w in zip(raw[::2], raw[1::2], window)]
				reference = amplitude(plain, rate // 16)
				if reference < 50 or level < 0.7 * reference:
					raise ValueError(f"Missing overlay at {ms} ms, {level:.1f} vs {reference:.1f}")
			continue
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
	threshold = max(voice, default=0) / 5
	edges = [i for i in range(1, len(voice)) if voice[i - 1] < threshold <= voice[i]]
	cycles = [a for a, b in zip(edges, edges[1:]) if 35 < b - a < 90]
	if len(cycles) != 1600 or abs(cycles[-1] - cycles[0] - 1599 * 60) > 60:
		raise ValueError(f"PCM1 rendered {len(cycles)} of 1600 cycles at 800 Hz")
	print("PCM1 rendered 1600 cycles at 800 Hz before reopening at 48 kHz")

	for start, shifted in [(550, 1378.125), (3000, 1500)]:
		block = side[start * 48:(start + 100) * 48]
		windowed = [sample * (1 - math.cos(2 * math.pi * i / 4800)) for i, sample in enumerate(block)]
		if amplitude(windowed, 1000) < max(100, 10 * amplitude(windowed, shifted)):
			raise ValueError(f"Incorrect oscillator rate with PCM1 active at {start} ms")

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
	for start, carrier, image in [(1600, 1102.5, 20947.5), (4800, 800, 7200), (4800, 800, 8800)]:
		block = side[start * 48:(start + 100) * 48]
		samples = [v * w for v, w in zip(block, window)]
		level = amplitude(samples, carrier)
		residual = amplitude(samples, image)
		if level < 30 or residual > level * 10 ** (-50 / 20):
			raise ValueError(f"PCM1 image at {image} Hz too strong or missing carrier: {residual:.2f} vs {level:.2f}")
		print(f"PCM1 {image} Hz image {residual:.3f} against {level:.1f} at {carrier} Hz")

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


def amplitude(samples, frequency, rate=48000):
	c = 2 * math.cos(2 * math.pi * frequency / rate)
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

	cursor = start + 300 * 48
	basis = [cmath.exp(-2j * math.pi * i / 24) for i in range(48)]
	for trial in range(3):
		start = next((i for i in range(cursor, len(right)) if abs(right[i]) > 10), None)
		if start is None or start + 890 * 48 > len(right):
			raise ValueError("Missing MDAIF EQ playback")
		channel = 0 if trial else 1
		side = samples[start * 2 + channel::2]
		tones = [sum(v * w for v, w in zip(side[i:i + 48], basis)) / 24 for i in range(0, 890 * 48, 48)]
		reference = sum(tones[600:660]) / 60
		if not trial:
			dsp_peak = side[:265 * 48]
		steady = tones[2:890] if trial else tones[2:250] + tones[300:890]
		if abs(reference) < 10 or min(map(abs, steady)) < 0.4 * abs(reference):
			raise ValueError(f"MDAIF EQ dropout on channel {channel}, trial {trial}")
		cursor = start + 950 * 48
		if trial == 2:
			for ms in (120, 400, 800):
				phase = cmath.phase(sum(tones[ms:ms + 60]) / reference)
				if abs(phase + 0.25847) > 0.02:
					raise ValueError(f"Unexpected off-grid EQ phase {phase:.4f} at {ms} ms")
			print("Off-grid profile matched the target phase")
			continue
		# Parallel bands have no cascade delay relative to bypass.
		for ms, expected in ((120, -0.25847), (400, 0.23838), (800, -0.25847)):
			level = sum(tones[ms:ms + 60]) / 60
			phase = cmath.phase(level / reference)
			if abs(phase - expected) > 0.02:
				raise ValueError(f"MDAIF EQ phase {phase:.4f} on channel {channel} at {ms} ms")
		if trial == 0:
			peak = max(abs(cmath.phase(tones[ms] / reference) + 0.25847) for ms in range(259, 263))
			if peak < 0.1:
				raise ValueError("Missing full-scale peak before the EQ change")
		for ms in range(263, 282):
			phase = cmath.phase(tones[ms] / reference)
			if ms < 266:
				valid = abs(phase + 0.25847) < 0.05
			elif ms >= 269:
				valid = abs(phase - 0.23838) < 0.05
			else:
				valid = -0.32 < phase < 0.30
			if not valid:
				raise ValueError(f"MDAIF EQ transition phase {phase:.4f} on channel {channel} at {ms} ms")
		print(f"MDAIF EQ trial {trial} channel {channel} restored bypass and re-enabled EQ")

	for trial in range(3):
		start = next((i for i in range(cursor, len(right)) if abs(right[i]) > 10), None)
		if start is None or start + 390 * 48 > len(right):
			raise ValueError("Missing EQ control")
		cursor = start + 500 * 48
		if trial == 1:
			extreme = right[start:start + 390 * 48]
			continue
		actual = extreme if trial else dsp_peak
		control = right[start:start + len(actual)]
		if not trial:
			error = max(abs(a - b) for a, b in zip(actual, control))
			print(f"EQ 48000 peak max difference from ARM {error}")
			if error > 3:
				raise ValueError("DSP EQ diverged from ARM on the full-scale impulse")
			continue
		# The 44.1 kHz converter starts at a different fractional phase on each open.
		for ms in (40, 120, 200, 320):
			levels = [amplitude(x[ms * 48:(ms + 40) * 48], 44100 / 24) for x in (actual, control)]
			if min(levels) < 100 or abs(20 * math.log10(levels[0] / levels[1])) > 0.1:
				raise ValueError(f"44.1 kHz extreme EQ diverged at {ms} ms: {levels}")
		for side in (actual, control):
			peak = max(range(len(side)), key=lambda i: abs(side[i]))
			if abs(peak - 13 * 960 * 48000 / 44100) > 12:
				raise ValueError("Missing or displaced full-scale impulse at 44.1 kHz")
		print("EQ 44100 extreme profile matched ARM before and after the peak")

	reference_tail = {}
	for tail, padded in ((0, False), (240, False), (240, True)):
		for rate, other in ((44100, 48000), (48000, 44100)):
			start = next((i for i in range(cursor, len(right)) if abs(right[i]) > 10), None)
			if start is None:
				raise ValueError(f"Missing {rate} Hz stream")
			frames = 12 * 960 + tail
			end = start + round(frames * 48000 / rate)
			tone = right[start + 960:end - 960]
			level = amplitude(tone, rate / 24)
			if level < 10 or amplitude(tone, other / 24) > level * 0.1:
				raise ValueError(f"Wrong PCM pitch at {rate} Hz")
			if amplitude(right[end - 480:end - 96], rate / 24) < level * 0.8:
				raise ValueError(f"Truncated {rate} Hz stream")
			padding = (720 if padded else 80) if tail else 0
			drained = end + round(padding * 48000 / rate)
			if end + 2400 > len(right) or max(map(abs, right[drained + 144:end + 2400])) > 10:
				raise ValueError(f"Repeated {rate} Hz tail")
			if tail:
				# The speaker can retain a DC offset while the DSP plays the zero padding.
				levels = []
				for i in range(end + 48, drained + 48, 48):
					window = right[i:i + 96]
					mean = sum(window) / len(window)
					levels.append(amplitude([v - mean for v in window], rate / 24) / level)
				if max(levels) > 0.1:
					raise ValueError(f"Repeated {rate} Hz tone after final block: {levels}")
				if padded:
					if abs(levels[0] - reference_tail[rate]) > 0.05:
						raise ValueError(f"Different {rate} Hz decay with explicit padding")
				else:
					reference_tail[rate] = levels[0]
				print(f"{rate} Hz padded={padded}, residual {max(levels):.3f}")
			cursor = end + 2400
			print(f"MDAIF {rate} Hz, {frames} frames, {rate / 24} Hz tone")



def check_underrun(wav):
	end = (len(wav) - 44) // 192
	if end < 3000:
		raise ValueError("Incomplete underrun capture")
	for channel in range(2):
		def level(ms, hz):
			samples = struct.unpack_from("<192h", wav, 44 + ms * 192)
			return amplitude(samples[channel::2], hz)

		for start, stop, hz in [(60, 400, 1000), (750, 1190, 2000), (1550, 1970, 4000)]:
			for ms in range(start, stop, 2):
				carrier = level(ms, hz)
				if carrier < 10 or any(level(ms, other) > carrier / 5 for other in (1000, 2000, 4000) if other != hz):
					raise ValueError(f"Incorrect {hz} Hz playback at {ms} ms on channel {channel}")
		for start, stop in [(430, 690), (1230, 1490), (2030, 2150)]:
			for ms in range(start, stop, 2):
				if max(level(ms, hz) for hz in (1000, 2000, 3000, 4000)) > 10:
					raise ValueError(f"PCM replay during gap at {ms} ms on channel {channel}")

		levels = {ms: level(ms, 3000) for ms in range(2020, 2240)}
		threshold = max(10, max(levels.values()) / 5)
		pulse = [ms for ms, value in levels.items() if value > threshold]
		if not 4 <= len(pulse) <= 8 or pulse[-1] - pulse[0] + 1 != len(pulse):
			raise ValueError(f"Missing or repeated isolated 5 ms write on channel {channel}: {pulse}")

		mono = []
		for ms in range(2240, end - 4, 4):
			block = struct.unpack_from("<384h", wav, 44 + ms * 192)[channel::2]
			# A partial onset or decaying tail cannot establish the frequency. Require a full 2 ms of signal.
			start = next((i for i in range(96) if abs(block[i]) > 10), None)
			if start is None or max(map(abs, block[start + 95:])) <= 10:
				mono.append("-")
				continue
			old = amplitude(block[start:start + 96], 500)
			new = amplitude(block[start:start + 96], 1000)
			mono.append("a" if old > max(10, new) else "b" if new > 10 else "-")
		if not re.fullmatch(r"-*a{75,125}-{25,70}b{40,}", "".join(mono)):
			raise ValueError(f"Receiver replay or dropout on channel {channel}: {''.join(mono)}")
		print(f"Channel {channel}: two speaker gaps recovered, isolated 5 ms write, receiver recovered")


if __name__ == "__main__":
	directory = Path(sys.argv[1])
	mode = sys.argv[2]
	if mode == "devimage":
		check_session_image(directory)
		print("Verified DevSound imports, playback worker security, MP3 and AMR controllers")
		sys.exit(0)
	wav = run_guest(directory, mode)
	if mode == "effects":
		check_effects(wav)
	elif mode == "eqscope":
		check_eqscope(wav, (directory / "boot.log").read_text(), sys.argv[3])
	elif mode == "streams":
		check_streams(wav, (directory / "boot.log").read_text())
	elif mode == "spatial":
		check_spatial(wav)
	elif mode == "speech":
		import numpy as np
		trace = (directory / "emu.log").read_text(errors="replace")
		mic = re.findall(r"\[HEADSET_MIC\]: (start: 8000 Hz|stop)", trace)
		if mic != ["start: 8000 Hz", "stop"] * 2:
			raise ValueError(f"Unexpected speech microphone transitions {mic}")
		mux = re.findall(r"WRITE\[1\] 57: (..)", trace)
		if mux.count("18") != 2 or mux[-1] != "00":
			raise ValueError(f"Unexpected speech microphone mux {mux}")
		samples = np.frombuffer(wav, dtype="<i2", offset=44)[::2].astype(float)
		blocks = samples[:len(samples) // 4800 * 4800].reshape(-1, 4800)
		spectrum = abs(np.fft.rfft(blocks)) / 2400
		bands = spectrum[:, [70, 130]]
		floor = np.maximum(5, blocks.std(axis=1) * 0.6)
		before, after = [np.flatnonzero(band > floor) for band in bands.T]
		if not 11 <= len(before) <= 16 or not 18 <= len(after) <= 21:
			raise ValueError(f"Incorrect media duration around speech: {len(before)}, {len(after)} windows")
		if before[-1] > after[0] or np.any(np.diff(before) != 1) or np.any(np.diff(after) != 1):
			raise ValueError("Overlapping or interrupted media around the speech route")
		previous = before[-1]
		for hz in (1000, 1500):
			tone = spectrum[:, hz // 10]
			windows = np.flatnonzero((tone > floor) & (tone > 10 * spectrum[:, 50]))
			if not 6 <= len(windows) <= 10 or np.any(np.diff(windows) != 1):
				raise ValueError(f"Unexpected {hz} Hz headset tone windows {windows}")
			if windows[0] <= previous or windows[-1] >= after[0]:
				raise ValueError(f"Speech tone {hz} Hz outside its headset interval")
			previous = windows[-1]
			print(f"Speech output {hz} Hz in {len(windows)} windows with 500 Hz input")
		print(f"Speech handoff: {len(before)} music windows before, {len(after)} after")
	elif mode == "wired":
		check_wired(wav, directory)
	elif mode == "devsession":
		check_session(wav)
	elif mode == "devtone":
		check_devtone(wav)
	elif mode == "devrecord":
		import numpy as np
		samples = np.frombuffer(wav, dtype="<i2", offset=44).reshape(-1, 2)[-24000:, 0]
		tone = amplitude(samples.tolist(), 500)
		if len(samples) < 24000 or tone < max(5, np.std(samples) * 0.6):
			raise ValueError(f"AMR replay missing 500 Hz tone, amplitude {tone:.1f}")
		print(f"AMR replay at 500 Hz, amplitude {tone:.1f}")
	elif wav is not None:
		control = None
		if mode == "position":
			control = ((directory / "boot.log").read_text(errors="replace"), int(sys.argv[3]))
		elif mode == "shared" or (mode in ("mixer", "oscillators") and os.environ.get("BOARD") == "siemens-e71"):
			control = run_guest(directory, mode, "control.bin")
		check_capture(wav, mode, control)
		if mode == "native" and sys.argv[3:] == ["simba"]:
			check_presets(wav)
