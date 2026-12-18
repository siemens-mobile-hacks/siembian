import argparse
from pathlib import Path
import socket
import subprocess
import tempfile
import time


SCCU_SLPCTRL_REFERR = 1 << 4


def wait_for_power(process, trace, serial, cold):
	registers = (
		"(SCU_RST_CON)", "(SCU_BOOT_FLAG)", "(PMIC_POWER)", "(GPIO_PIN59_", "(GPIO_PIN62_",
		"(EBU_ADDRSEL0)", "(EBU_BUSCON0)", "(EBU_BUSAP0)",
	)
	deadline = time.monotonic() + 180
	with trace.open() as stream:
		events = []
		request = None
		full_sleeps = 0
		calibrated = False
		frame_seen = False
		frame_priority = False
		rtc_started = False
		while time.monotonic() < deadline:
			for line in stream:
				if "(SCCU_SLPCTRL)" in line and "READ[" in line and (int(line.split()[3], 16) & SCCU_SLPCTRL_REFERR):
					raise RuntimeError(f"SCCU rejected the reference clock: {line}")
				if "(SCCU_REF)" in line and "READ[" in line:
					ref = int(line.split()[3], 16)
					refpos = (ref >> 16) & 0x1fff
					refout = ref & 0x1fff
					if refpos != 128 or refout <= 16:
						raise RuntimeError(f"Invalid SCCU calibration: {line}")
					calibrated = True
				if "(SCCU_TDMINI)" in line and "WRITE[" in line:
					if request is not None:
						raise RuntimeError(f"SCCU restarted before wake: {line}")
					request = int(line.split()[3], 16)
					cpu_stopped = False
					if not cold or not 6 <= request <= 474:
						raise RuntimeError(f"Unexpected SCCU entry: {line}")
				if request is not None and "(SCCU_SCCUCLKSTA)" in line and "READ[" in line:
					if not (int(line.split()[3], 16) & 1):
						cpu_stopped = True
				if "(SCCU_TDMOUT)" in line and "READ[" in line:
					elapsed = int(line.split()[3], 16)
					if request is None or elapsed > request:
						raise RuntimeError(f"Invalid SCCU wake: {line}")
					if cpu_stopped and elapsed == request:
						full_sleeps += 1
					request = None
				if "(SCU_RST_CON)" in line and "WRITE[" in line:
					if not rtc_started:
						raise RuntimeError("Missing RTC startup before reset")
					if not calibrated:
						raise RuntimeError("Missing SCCU calibration before reset")
					calibrated = False
					frame_seen = False
					rtc_started = False
					frame_priority = False
				if not rtc_started:
					if "WRITE[" in line and "(VIC_CON119" in line:
						frame_priority = "00000008 (VIC_CON119" in line
					if "00000077 (VIC_IRQ_CURRENT)" in line:
						if not frame_priority:
							raise RuntimeError("TPU INT0 delivered without EL71 priority 8")
						frame_seen = True
					if "(RTC_CTRL)" in line and "READ[" in line:
						if not frame_seen:
							raise RuntimeError("RTC startup preceded the first TPU frame interrupt")
						rtc_started = True
				if "(SCU_RST_SR)" in line and "HDRST" in line:
					events.append("HDRST")
				if "(SCU_RST_SR)" in line and "WDTRST" in line:
					raise RuntimeError(f"Watchdog reset during reboot: {line}{events[-10:]}")
				if "[SCU]: watchdog" in line:
					events.append(line.strip())
				if "WRITE[" in line and any(reg in line for reg in registers):
					events.append(line)
			output = serial.read_text(errors="replace")
			if "Power test FAIL" in output:
				raise RuntimeError(output[-512:])
			if cold and "Power test request" in output:
				raise RuntimeError(output[-512:])
			if any("POWEROFF" in line for line in events):
				if not rtc_started:
					raise RuntimeError("Missing RTC startup trace")
				if not calibrated:
					raise RuntimeError("Missing SCCU calibration before shutdown")
				if cold and (full_sleeps < 2 or request is not None):
					raise RuntimeError(f"Expected repeated deep sleep, full cycles {full_sleeps}, pending {request}")
				if cold:
					print(f"Power test full SCCU cycles {full_sleeps}")
				return output, events
			if process.poll() is not None:
				raise RuntimeError(output[-512:])
			time.sleep(0.1)
	raise TimeoutError(output[-512:])


def stop_emulator(monitor, cold):
	with socket.socket(socket.AF_UNIX) as control:
		control.settimeout(10)
		control.connect(str(monitor))
		commands = ["stop"]
		if not cold:
			mailbox = monitor.with_suffix(".sram")
			commands.append(f'pmemsave 0x80000 7 "{mailbox}"')
		commands.append("quit")
		for command in commands:
			response = b""
			while b"(qemu)" not in response:
				chunk = control.recv(4096)
				if not chunk:
					raise RuntimeError("Monitor closed")
				response += chunk
			control.sendall((command + "\n").encode())
	if not cold:
		record = mailbox.read_bytes()
		if record != bytes.fromhex("01 04 05 01 49 00 48"):
			raise RuntimeError(f"Unexpected EL71 reset record: {record.hex(' ')}")


def boot(flash, card, cold):
	monitor = flash.with_suffix(".sock")
	serial = flash.with_suffix(".serial")
	trace = flash.with_suffix(".log")
	serial.write_text("")
	cmd = [Path(__file__).with_name("run.sh"), flash, serial, "--rw", "--trace-io", "scu,pmic,ebu,gpio,vic,rtc,sccu"]
	cmd.extend(["--accessory", "none" if cold else "data-cable"])
	cmd.extend(["--trace-log", "scu", "--qemu-monitor", f"unix:{monitor},server,nowait"])
	if card:
		cmd.extend(["--sdcard", card])
	cmd.extend(["--", "-no-shutdown"])
	with trace.open("wb") as log:
		process = subprocess.Popen(cmd, stdout=log, stderr=log)
		try:
			output, events = wait_for_power(process, trace, serial, cold)
			stop_emulator(monitor, cold)
			if process.wait(timeout=10):
				raise RuntimeError("Emulator shutdown failed")
		finally:
			if process.poll() is None:
				process.terminate()
			process.wait(timeout=10)

	for line in output.splitlines():
		if line.startswith("Power test"):
			print(line)
	requests = [line for line in output.splitlines() if line.startswith("Power test request")]
	if requests != ([] if cold else ["Power test request 3", "Power test request 2"]):
		raise RuntimeError(output[-1024:])
	boots = 1 if cold else 2
	if output.count("Power test SD OK") != (boots if card else 0):
		raise RuntimeError("Unexpected SD mount or data mismatch")
	if sum("(SCU_RST_CON)" in line for line in events) != (0 if cold else 1):
		raise RuntimeError("Unexpected guest SCU reset count")
	if cold:
		if output.count("Power test frame clock ") != 1:
			raise RuntimeError("Missing frame clock measurement")
		if output.count("Power test MTC shutdown") != 1 or output.count("Power test cold boot OK") != 1:
			raise RuntimeError(output[-1024:])
		return
	reset = next(i for i, line in enumerate(events) if "(SCU_RST_CON)" in line)
	watchdog = [line for line in events[:reset] if "(GPIO_PIN62_" in line]
	if not watchdog or "DATA(LOW)" not in watchdog[-1]:
		raise RuntimeError("PM_WADOG was not low at reset")
	sequence = iter(events)
	for marker in (
		"WDT_TIME(12S)", "F430010C: 00000100", "F430010C: 00000500",
		"A0000011 (EBU_ADDRSEL0)", "80520600 (EBU_BUSCON0)", "FFFFFFFF (EBU_BUSAP0)",
		"F430010C: 00002100", "F430010C: 00000100", "00000000 (SCU_BOOT_FLAG)",
		"00000000 (SCU_RST_CON)", "HDRST", "POWEROFF",
	):
		if not any(marker in line for line in sequence):
			raise RuntimeError(f"Missing or out-of-order event: {marker}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("--sd", action="store_true")
	args = parser.parse_args()
	with tempfile.TemporaryDirectory() as directory:
		flash = Path(directory) / "power.bin"
		before = args.fullflash.read_bytes()
		flash.write_bytes(before)
		card = None
		if args.sd:
			card = Path(directory) / "card.img"
			subprocess.run(["mkfs.fat", "-C", "-F", "16", card, "65536"], check=True)
		boot(flash, card, False)
		boot(flash, card, True)
		after = flash.read_bytes()
		if before[:0x3700000] != after[:0x3700000] or before[0x3f40000:] != after[0x3f40000:]:
			raise RuntimeError("Write outside the RM-170 C: volume")
		print("PASS guest restart, direct shutdown, cold boot, standby and MTC shutdown")


if __name__ == "__main__":
	main()
