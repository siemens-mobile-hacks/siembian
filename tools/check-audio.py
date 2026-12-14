"""Run a TextShell guest audio regression."""
from pathlib import Path
import re
import struct
import subprocess
import sys
import time


def run_guest(directory, mode):
	result = {"click": "Key click", "script": "Audio script", "startup": "Mdaif startup", "isi": "ISI audio"}[mode]
	result += " regression result "
	serial = directory / "boot.log"
	cmd = ["tools/run.sh", directory / "test.bin", serial, "--rw"]
	wav = directory / "test.wav"
	if mode == "click":
		cmd.extend(["--trace-io", "PMIC", "--", "-audio", f"wav,path={wav},out.frequency=48000", "-monitor", "stdio"])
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
				if mode == "click":
					process.communicate(b"quit\n", timeout=10)
			finally:
				if process.poll() is None:
					process.terminate()
					process.wait(timeout=10)
	output = serial.read_text(errors="replace")
	if result + "0" not in output.splitlines() or "FAULT:" in output:
		raise RuntimeError(output[-1024:])
	print(next(line for line in output.splitlines() if "regression result" in line))
	if mode == "click":
		trace = (directory / "emu.log").read_text(errors="replace")
		mono = re.findall(r"WRITE\[1\] 42: (..)", trace)
		triggers = [value for value in mono if int(value, 16) & 8]
		expected = ["08"] * 2
		if triggers != expected:
			raise ValueError(f"Unexpected PASIC click writes {triggers}")
		print(f"PASIC triggers {triggers}")
		check_click(wav.read_bytes())


def check_click(wav):
	if (wav[:4] != b"RIFF" or wav[8:16] != b"WAVEfmt " or wav[36:40] != b"data"
			or struct.unpack_from("<HHIIHH", wav, 20) != (1, 2, 48000, 192000, 4, 16)):
		raise ValueError("Expected 48 kHz stereo S16LE capture")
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


if __name__ == "__main__":
	run_guest(Path(sys.argv[1]), sys.argv[2])
