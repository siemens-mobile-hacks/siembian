import io
import os
from pathlib import Path
import signal
import subprocess
import sys
import time


def run(flash, serial, result, *extra):
	serial.write_bytes(b"")
	args = ["tools/run.sh", flash, serial, "--rw", "--qemu-accel", "tcg,vcpu-timers=on", *extra]
	env = dict(os.environ, BOARD="siemens-e71")
	with subprocess.Popen(args, env=env, start_new_session=True) as process:
		try:
			deadline = time.monotonic() + 150
			while process.poll() is None and time.monotonic() < deadline:
				lines = serial.read_text(errors="replace").splitlines()
				if any(line.startswith((result, "FAULT:")) for line in lines):
					break
				time.sleep(0.2)
		finally:
			try:
				os.killpg(process.pid, signal.SIGTERM)
			except ProcessLookupError:
				pass
			process.wait(timeout=10)
	lines = serial.read_text(errors="replace").splitlines()
	if result + " 0" not in lines or any(line.startswith("FAULT:") for line in lines):
		raise RuntimeError(lines[-12:])
	return lines


def main():
	if sys.argv[1:] == ["--driver"]:
		lines = run(Path("build/camera.bin"), Path("build/camera.serial"), "Camera result")
		if "Clock test result 0" not in lines:
			raise RuntimeError("Camera clock tree check failed")
		if "Camera bus NACK -1 restored 1 PMIC 0" not in lines:
			raise RuntimeError("I2C isolation check failed")
		print("\n".join(line for line in lines if line.startswith("Camera ")))
		return
	if sys.argv[1:]:
		raise SystemExit("usage: test-ecam.py [--driver]")

	from PIL import Image
	flash = Path("build/simba-hybrid-rm170-ecam-sg2-16m.bin")
	serial = Path("build/ecam.serial")
	scene = Path("build/ecam.png")
	colors = [(208, 32, 32), (32, 208, 32), (32, 32, 208), (208, 208, 208)]
	image = Image.new("RGB", (1280, 1024))
	for index, color in enumerate(colors):
		image.paste(color, (index * 320, 0, (index + 1) * 320, 1024))
	image.save(scene)
	lines = run(flash, serial, "ECam result", "--camera", f"image:{scene}")
	if "ECam observer2 OK" not in lines:
		raise RuntimeError(lines[-8:])
	jpeg = bytes.fromhex("".join(line[4:] for line in lines if line.startswith("JPG ")))
	frame = Image.open(io.BytesIO(jpeg))
	if frame.size != (320, 240):
		raise RuntimeError(frame.size)
	for index, expected in enumerate(colors):
		actual = frame.getpixel((40 + 80 * index, 120))
		if max(abs(a - b) for a, b in zip(actual, expected)) > 8:
			raise RuntimeError(f"stripe {index}: {actual}, expected {expected}")
	print("PASS ECam preview, JPEG, video and power cycle")


if __name__ == "__main__":
	main()
