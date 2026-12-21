"""Test a linked RM-170 image using a clean v45 fullflash with a v1 EELITE block 67."""
import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import re
import signal
import struct
import subprocess
import time

flash = Path("build/battery-test.bin")
serial = Path("build/battery-test.log")
trace = Path("build/battery-test-emu.log")
config = Path("build/battery-test.toml")


def calibration(image):
	for entry in range(0x40000, 0x7ffe0, 32):
		state, key, size, offset = struct.unpack_from("<4I", image, entry)
		if state & 0xaaaaaaaa == 0xaaaaaa80 and key == 0x01000043 and size & 0xffff == 500:
			return entry + 4, 0x40000 + offset
	raise ValueError("Expected a v45 EELITE v1 ADC block")


def boot(board, expected, rejection=None, diagnostic=None):
	serial.write_text("")
	command = ["tools/run.sh", flash, serial, "--trace-io", "gpio,pmic,adc"]
	env = dict(os.environ, SIMBA_BOARD_CONFIG=str(config.resolve()))
	with trace.open("wb") as stream:
		process = subprocess.Popen(command, env=env, stdout=stream, stderr=stream, start_new_session=True)
		try:
			deadline = time.monotonic() + 15
			while time.monotonic() < deadline:
				log = serial.read_text(errors="replace")
				if process.poll() is not None or "LCD: panel" in log or "FAULT:" in log:
					break
				time.sleep(.1)
		finally:
			if process.poll() is None:
				os.killpg(process.pid, signal.SIGTERM)
			process.wait(timeout=10)
	log = serial.read_text(errors="replace")
	io = trace.read_text(errors="replace")
	if expected is None:
		assert "Battery: VBAT" not in log, log
	else:
		assert f"Battery: VBAT {expected} mV" in log and "id 61, vendor UNKN. BATT, model SLIM" in log, log
	if diagnostic:
		assert diagnostic in log, log
	assert "PASIC: previous shutdown:" in log and "FAULT:" not in log, log
	if not rejection:
		assert "LCD: panel" in log and "Startup cancelled" not in log, log
	else:
		assert f"Startup cancelled: {rejection}" in log, log
		assert "POWEROFF" in io and "LCD: panel" not in log, log
	for address in ["F430011C", "F43001E0"]:
		writes = re.findall(r"WRITE\[4\] " + address + r": (\w+)", io)
		if board == "siemens-el71":
			assert writes == ["00000500"], writes
			assert io.index(address + ": 00000500") < io.index("ADC_CTRL)")
		else:
			assert "00000500" not in writes, writes
	steps = re.findall(r"WRITE\[4\] F4C00018: A800(\w{4})", io)
	assert steps[:12] == ([] if expected is None else ["0002", "0042", "4018", "4058", "4018", "4058",
		"4018", "4058", "4008", "4048", "2008", "2048"]), steps
	print(board, diagnostic or f"{expected} mV", rejection or "normal boot", "PASS", flush=True)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("image", type=Path)
	parser.add_argument("rom", type=Path)
	args = parser.parse_args()
	board = os.environ.get("BOARD", "siemens-el71")
	if board not in ("siemens-el71", "siemens-e71"):
		parser.error("Expected an EL71 or E71 board")
	base = Path.home() / "dev/sie/pmb887x-emu/hwdb/board" / (board + ".toml")
	with ExitStack() as cleanup:
		for path in (flash, flash.with_suffix(".bin.esn"), serial, trace, config):
			if path.exists() or path.is_symlink():
				parser.error(f"Test output already exists: {path}")
			cleanup.callback(path.unlink, missing_ok=True)
		run_cases(args, board, base)



def run_cases(args, board, base):
	config.write_text(f'[board]\nextends = "{os.path.relpath(base, config.parent)}"\n'
		'[peripheral.BATTERY]\nprops = { voltage = 3700, bsi = 16500 }\n')
	subprocess.run(["python3", "tools/mkflash.py", args.image, args.rom, flash,
		"--flash-size", "0x4000000", "--rom-size", "0x3680000"], check=True)
	image = bytearray(flash.read_bytes())
	entry, block = calibration(image)
	record = block + 28 + 4 * image[block + 9]
	assert image[record:record+4] == b"\x00\x00\x04\x00"
	for mv, rejection in [(3200, "VBAT 3200 mV <= 3200 mV"), (3201, None),
			(2800, "VBAT 2800 mV <= 3200 mV"), (-1, "battery measurement failed (-20)")]:
		# The virtual divider gives ADC code 3379. Change only the calibration in the disposable flash.
		struct.pack_into("<HH", image, record + 4, 3000, 10137 - mv)
		flash.write_bytes(image)
		boot(board, mv, rejection)
	assert image[record+8:record+12] == bytes([2, 0, 4, 0])
	struct.pack_into("<HH", image, record + 4, 3000, 6937)
	struct.pack_into("<H", image, record + 12, 0)
	flash.write_bytes(image)
	boot(board, 3200, "VBAT 3200 mV <= 3200 mV", "BSI unavailable")
	struct.pack_into("<H", image, record + 4, 0)
	flash.write_bytes(image)
	boot(board, None, "battery measurement failed (-20)", "invalid VBAT or layout")
	assert image[record+16:record+20] == bytes([4, 0, 4, 0])
	struct.pack_into("<H", image, record + 4, 3000)
	struct.pack_into("<H", image, record + 12, 4037)
	struct.pack_into("<Hh", image, record + 20, 1000, -852)
	flash.write_bytes(image)
	boot(board, 3200, "VBAT 3200 mV <= 3200 mV", "-0.5 C")
	struct.pack_into("<H", image, record + 20, 0)
	flash.write_bytes(image)
	boot(board, None, "battery measurement failed (-20)", "invalid NTC calibration")
	struct.pack_into("<HHHH", image, block, 3200, 4100, 3500, 1000)
	struct.pack_into("<HHHHHH", image, block + 8, 991, 65506, 991, 65506, 4037, 8271)
	struct.pack_into("<I", image, entry, 67)
	flash.write_bytes(image)
	boot(board, 3697)
	with config.open("a") as stream:
		stream.write("[startup.ONLINE]\nkeys = []\n")
	boot(board, 3697, "no power key, restart or RTC alarm")


if __name__ == "__main__":
	main()
