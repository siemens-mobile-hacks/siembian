# Check EL71 v45 accessory signatures on a disposable Simba fullflash.
import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import time

PROFILES = {
	"headset-mono": "Headset mono (HHS-100/110) (code 1b, type 4)",
	"headset-stereo": "Headset stereo (HHS-150) (code 13, type 5)",
	"music-cable": "Music Cable (IHM-100) (code 5b, type 19)",
	"tty": "TTY (code 51, type 15)",
	"data-cable": "Data Cable (DCA-510) (code dd, type 6)",
	"usb-cable": "USB Cable (DCA-140) (code 5d, type 9)",
	"usb-cable-nc": "USB Cable (DCA-140 no HUB) (code 4c, type 11)",
	"boot-box": "Boot-Box (code 88, type 7)",
	"atc-device": "ATC-Device (code ee, type 24)",
}


def wait_for(process, log, expected, require_dos=True):
	deadline = time.monotonic() + 60
	while time.monotonic() < deadline:
		if process.poll() is not None:
			raise RuntimeError(f"Emulator exited with {process.returncode}")
		if log.exists():
			lines = log.read_bytes().split(b"\n")[:-1]
			events = [line.split(b"PhyWAS ", 1)[1].rstrip(b"\r").decode() for line in lines if b"PhyWAS " in line]
			if events != expected[:len(events)]:
				raise RuntimeError(f"Expected {expected}, got {events}")
			if events == expected and (not require_dos or any(b"CDosServer::ConstructL" in line for line in lines)):
				return
		time.sleep(0.1)
	raise TimeoutError(f"Waiting for {expected}, require_dos={require_dos}")


def wait_marker(process, log, marker, offset=0):
	deadline = time.monotonic() + 60
	while time.monotonic() < deadline:
		if process.poll() is not None:
			raise RuntimeError(f"Emulator exited with {process.returncode}")
		if marker in log.read_bytes()[offset:]:
			return
		time.sleep(0.005)
	raise TimeoutError(f"Waiting for {marker!r}")


def build_test_rom(root, flash, uart):
	target = "baseport/drivers/serial/test/uarttx.mmp" if uart else "baseport/siemens/test/phywastest.mmp"
	subprocess.run([sys.executable, "tools/mmpbuild.py", "build", "-I", "baseport/siemens", target], check=True)
	image = root / "phywas.img"
	oby = root / "phywas.oby"
	lines = Path("build/rom/textshell.oby").read_text().splitlines()
	rom_size = next(line.split("=")[1] for line in lines if line.startswith("romsize="))
	lines[0] = f"romname={image}"
	if uart:
		lines = [line.replace("/eshell.exe", "/uarttx.exe") for line in lines]
	else:
		lines.append(r"extension[0x09880001]= build/epoc32/release/armv5/urel/_sg2_phywastest.dll \sys\bin\phywastest.dll")
	oby.write_text("\n".join(lines) + "\n")
	subprocess.run(["build/hosttools/rombuild", f"-logfile={root}/phywas-rom.log", oby], check=True)
	subprocess.run([sys.executable, "tools/mkflash.py", flash, image, root / "phywas.bin",
		"--flash-size", str(flash.stat().st_size), "--rom-size", rom_size], check=True)


def read_prompt(control):
	response = b""
	while b"(qemu)" not in response:
		chunk = control.recv(4096)
		if not chunk:
			raise RuntimeError("Monitor closed")
		response += chunk
	if b"Error:" in response:
		raise RuntimeError(response)


def plug(control, name):
	control.sendall(f"qom-set IO_CONNECTOR accessory {name}\n".encode())
	read_prompt(control)


def test_uart(process, log, control):
	wait_marker(process, log, b"ZZZZZZZZ")
	plug(control, "none")
	wait_marker(process, log, b"UART TX result 0\r\n")
	data = log.read_bytes()
	start = data.index(b"ZZZZZZZZ")
	if b"UART busy" in data or not data[start:].startswith(b"Z" * 16384 + b"UART TX result 0"):
		raise RuntimeError(f"Unexpected UART output after unplug, tail {data[-80:]!r}")
	plug(control, "data-cable")
	wait_marker(process, log, b"PhyWAS Data Cable (DCA-510) (code dd, type 6)", len(data))
	print("PASS clean UART TX during unplug and debug output after close", flush=True)


def test_board(root, board):
	include = board.parent / "include/siemens-sg2-elka.toml"
	mixins = include.parent / "mixins"
	base = (mixins / "siemens-accessory-nano.toml").read_text()
	profiles = """accessories = {
	test-44 = { gpio = { AC_RX = 0, AC_CTS = 0, AC_RTS = 1, AC_DCD = 0 }, },
	test-cc = { gpio = { AC_RX = 1, AC_CTS = 0, AC_RTS = 1, AC_DCD = 0 }, },
	test-99 = { gpio = { AC_RX = 1, AC_CTS = 0, AC_RTS = 0, AC_DCD = 1 }, },
	test-5d = { gpio = { AC_RX = "AC_TX", AC_CTS = 0, AC_RTS = 0, AC_DCD = 0 }, },
	test-57 = { gpio = { AC_RX = 0, AC_CTS = "AC_TX", AC_RTS = 0, AC_DCD = 0 }, },
	test-5f = { gpio = { AC_RX = "AC_TX", AC_CTS = "AC_TX", AC_RTS = 0, AC_DCD = 0 }, },"""
	(root / "phywas-accessory.toml").write_text(base.replace("accessories = {", profiles, 1))
	shared = include.read_text().replace("mixins/siemens-accessory-nano.toml", "phywas-accessory.toml")
	(root / "phywas-shared.toml").write_text(shared.replace("mixins/", os.path.relpath(mixins, root) + "/"))
	target = root / "phywas-board.toml"
	target.write_text(board.read_text().replace("include/" + include.name, "phywas-shared.toml"))
	return target


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("--standalone", action="store_true", help="Boot TextShell without ISI with stereo attached")
	tests = parser.add_mutually_exclusive_group()
	tests.add_argument("--uart", action="store_true", help="Repack TextShell to unplug USART0 during a 16 KiB write")
	tests.add_argument("--subscriptions", action="store_true",
		help="Repack the built TextShell ROM with the PhyWAS subscriber test")
	parser.add_argument("--el71-board", type=Path, help="Copy siemens-el71.toml and add serial, VBUS and button profiles")
	args = parser.parse_args()
	standalone = args.standalone or args.subscriptions or args.uart
	root = Path("build").resolve()
	outputs = ["phywas.bin", "phywas.bin.esn", "phywas-serial.log", "phywas-monitor.sock"]
	if args.subscriptions or args.uart:
		outputs.extend(["phywas.img", "phywas.oby", "phywas-rom.log"])
	if args.el71_board:
		outputs.extend(["phywas-accessory.toml", "phywas-shared.toml", "phywas-board.toml"])
	with ExitStack() as cleanup:
		for name in outputs:
			path = root / name
			if path.exists() or path.is_symlink():
				parser.error(f"Test output already exists: {path}")
			cleanup.callback(path.unlink, missing_ok=True)
		flash = root / "phywas.bin"
		if args.subscriptions or args.uart:
			build_test_rom(root, args.fullflash, args.uart)
		else:
			shutil.copyfile(args.fullflash, flash)
		if standalone:
			rom = flash.read_bytes()
			if "eshell.exe".encode("utf-16le") not in rom or "isi.dll".encode("utf-16le") in rom:
				raise ValueError("Expected a TextShell image without ISI")
		log = root / "phywas-serial.log"
		monitor = root / "phywas-monitor.sock"
		initial = "headset-stereo" if standalone else "none"
		if args.uart:
			initial = "data-cable"
		cmd = [Path(__file__).with_name("run.sh"), flash, log, "--accessory", initial,
			"--qemu-monitor", f"unix:{monitor},server,nowait",
			"--", "-global", "accessory-connector.replug-delay-ms=0"]
		env = os.environ.copy()
		if args.el71_board:
			env["SIMBA_BOARD_CONFIG"] = str(test_board(root, args.el71_board))
		process = subprocess.Popen(cmd, env=env)
		try:
			expected = [PROFILES[initial]] if standalone else []
			wait_for(process, log, expected, not standalone)
			with socket.socket(socket.AF_UNIX) as control:
				control.connect(str(monitor))
				control.settimeout(5)
				read_prompt(control)

				if args.uart:
					test_uart(process, log, control)
					return

				def check(name, *events):
					plug(control, name)
					expected.extend(events)
					wait_for(process, log, expected, not standalone)

				if args.subscriptions:
					wait_marker(process, log, b"Observer stereo")
					check("none", "disconnected")
					wait_marker(process, log, b"Observer removed")
					check("headset-mono", PROFILES["headset-mono"])
					wait_marker(process, log, b"Observer mono")
					check("none", "disconnected")
					print("PASS late subscription, duplicate, cancellation and removal", flush=True)
					return
				if standalone:
					check("none", "disconnected")
					print("PASS stereo at boot without ISI", flush=True)

				for profile, signature in PROFILES.items():
					check(profile, signature)
					check("none", "disconnected")
					print(f"PASS {profile}", flush=True)

				check("data-cable", PROFILES["data-cable"])
				check("headset-stereo", "disconnected", PROFILES["headset-stereo"])
				check("none", "disconnected")
				check("usb-cable", PROFILES["usb-cable"])
				check("data-cable", "disconnected", PROFILES["data-cable"])
				check("usb-cable", "disconnected", PROFILES["usb-cable"])
				check("none", "disconnected")
				print("PASS direct cable changes", flush=True)

				for source, replacement, power in [("headset-mono", "usb-cable", 0), ("usb-cable", "headset-stereo", 1)]:
					offset = log.stat().st_size
					plug(control, source)
					wait_marker(process, log, f"Accessory settling VBUS {power}".encode(), offset)
					plug(control, "none")
					plug(control, replacement)
					wait_marker(process, log, f"VBUS changed during settling {1 - power}".encode(), offset)
					expected.append(PROFILES[replacement])
					wait_for(process, log, expected, not standalone)
					check("none", "disconnected")
				print("PASS VBUS during settling", flush=True)

				if args.el71_board:
					check("test-5d", "USB Cable (DCA-140 HUB down) (code 5d, type 10)")
					check("usb-cable", "disconnected", "USB Cable (DCA-140) (code 5d, type 9)")
					check("test-5d", "disconnected", "USB Cable (DCA-140 HUB down) (code 5d, type 10)")
					check("none", "disconnected")
					print("PASS VBUS without signature change", flush=True)
					check("test-44", "Data Cable (DCA-100) (code 44, type 23)")
					plug(control, "test-cc")
					check("none", "disconnected")
					check("test-cc", "Data Cable (DCA-510) (code cc, type 6)")
					check("none", "disconnected")
					check("test-99", "Boot-Box (code 99, type 8)")
					check("none", "disconnected")
					print("PASS serial RX qualification", flush=True)
					for headset, pressed in [("headset-mono", "test-5f"), ("headset-stereo", "test-57")]:
						check(headset, PROFILES[headset])
						check(pressed, "button 1")
						check(headset, "button 0")
						check("none", "disconnected")
						print(f"PASS {headset} button", flush=True)
		finally:
			process.terminate()
			process.wait(timeout=10)


if __name__ == "__main__":
	main()
