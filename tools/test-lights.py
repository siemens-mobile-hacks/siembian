"""Check SG2 light timing, SIM supply isolation and vibrator writes in guest time."""
from pathlib import Path
import os
import re
import signal
import subprocess
import time

out = Path("build/simcheck")
rom = Path("baseport/siemens/rom")
flash = out.with_suffix(".bin")
serial = out.with_suffix(".log")
trace = Path("build/simcheck-emu.log")


def build():
	subprocess.run(["python3", "tools/mmpbuild.py", "export", "baseport/drivers/drivers.inf"], check=True)
	subprocess.run(["python3", "tools/mmpbuild.py", "build", "-I", "baseport/siemens",
		"baseport/siemens/pasic/pasic.mmp", "baseport/siemens/test/pasictest.mmp",
		"baseport/siemens/isi.mmp", "baseport/drivers/isi/test/lights.mmp"], check=True)
	oby = (rom / "textshell.oby").read_text().splitlines()
	oby[0] = f"romname={out}.img"
	isi = next(line for line in (rom / "hybrid.oby").read_text().splitlines() if "_sg2_isi.dll" in line)
	pasic = r"extension[0x09880001]= build/epoc32/release/armv5/urel/_sg2_pasictest.dll \sys\bin\pasictest.dll"
	oby.extend([(rom / "system.oby").read_text(), pasic, isi])
	source = out.with_suffix(".oby")
	source.write_text(("\n".join(oby) + "\n").replace("/eshell.exe", "/isilightstest.exe"))
	subprocess.run(["build/hosttools/rombuild", f"-logfile={out}-rom.log", source], check=True)
	subprocess.run(["python3", "tools/mkflash.py", os.environ["SIMBA_BASE_FULLFLASH"], out.with_suffix(".img"),
		flash, "--flash-size", "0x4000000", "--rom-size", "0x2F80000"], check=True)


def boot():
	serial.write_text("")
	command = ["tools/run.sh", flash, serial, "--trace-io", "gpio,pmic", "--trace-time"]
	with trace.open("wb") as log:
		process = subprocess.Popen(command, start_new_session=True, stdout=log, stderr=log)
		try:
			deadline = time.monotonic() + 150
			while time.monotonic() < deadline:
				output = serial.read_text(errors="replace")
				if "regression result" in output or "FAULT:" in output or process.poll() is not None:
					break
				time.sleep(0.1)
			if "ISI lights regression result 0" not in output:
				raise RuntimeError(output[-600:])
		finally:
			if process.poll() is None:
				os.killpg(process.pid, signal.SIGTERM)
			process.wait(timeout=10)


def check(board):
	writes = re.findall(r"\[\s*([\d.]+)\] \[(GPIO|PMIC)\] WRITE\[\d+\] ([0-9A-F]+): ([0-9A-F]+)",
		trace.read_text(errors="replace"))
	mux = [int(value, 16) for _, chip, address, value in writes if chip == "PMIC" and address == "4D"]
	assert mux[:5] == [0x01, 0x41, 0x42, 0x02, 0x00], mux
	off_mask = 0x0d if board == "siemens-el71" else 0x05
	supplies = [(address, int(value, 16)) for _, chip, address, value in writes
		if chip == "PMIC" and address in ("06", "0A")]
	assert supplies == [("06", off_mask), ("0A", 0x06), ("06", off_mask | 0x10), ("06", off_mask)], supplies
	gpio = []
	control = []
	keypad = []
	display = []
	registers = {("GPIO", "F4300064"): gpio, ("PMIC", "14"): control,
		("PMIC", "12"): display, ("PMIC", "13"): keypad}
	for stamp, chip, address, value in writes:
		events = registers.get((chip, address))
		if events is not None:
			events.append((float(stamp) * 1000, int(value, 16)))
	if board == "siemens-el71":
		led = gpio
		off, on = 0x500, 0x700
		assert all(value & 3 == 2 for _, value in control), control
	else:
		assert not gpio, gpio
		led = control[1:]
		off, on = 0xb8, 0xb9
	assert [value for _, value in led] == [off, on, off, on, off, on, off], led
	assert [value for _, value in keypad] == [20, 0, 0], keypad
	assert [value for stamp, value in display if stamp >= led[1][0]] == [64], display
	for start, end, ms in [(led[3], led[4], 100), (led[4], led[5], 200), (keypad[0], keypad[1], 200)]:
		assert abs(end[0] - start[0] - ms) < 10, (start, end, ms)
	vibra = [(address, int(value, 16)) for _, chip, address, value in writes
		if chip == "PMIC" and address in ("47", "07")]
	assert vibra[-2:] == [("47", 42), ("47", 0)], vibra
	print(board, "MICBIAS, SIM supply, ISI lights and vibra PASS")


if __name__ == "__main__":
	board = os.environ.get("BOARD", "siemens-el71")
	if board not in ("siemens-el71", "siemens-e71"):
		raise SystemExit("Use BOARD=siemens-el71 or BOARD=siemens-e71")
	build()
	boot()
	check(board)
