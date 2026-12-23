"""Trace stock S60 headset mode on a normal RM-170 or RM-133 hybrid."""

import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import signal
import socket
import subprocess
import time

from accessory_board import plug, read_prompt
from mkflash import ROM_OFFSET
from romlink import ROM_BASE, Rom


def breakpoint_addresses(flash):
	rom = Rom(flash[ROM_OFFSET:], ROM_BASE)
	files = {path[-1].lower(): address for path, _, _, address, _ in rom.files() if len(path) == 3}

	def entry(name, ordinal, signature):
		table = rom.u32(files[name] + 0x40)
		address = rom.u32(table + 4 * (ordinal - 1)) & ~1
		if not rom.contains(address) or not rom.data.startswith(bytes.fromhex(signature), address - ROM_BASE):
			raise ValueError(f"Unknown {name} ordinal {ordinal} at {address:#x}")
		return address

	event = entry("dossrv.dll", 54, "13b501aa39210423fff7d3fe1cbd")
	query = entry("dsclient.dll", 86, "10b50400042288b00423684600f078ea00220123694603a800f0d2fa03490200091d200000f0ece908b010bd")
	return event, query + 40


def trace_commands(remote, event, result):
	return f"""set pagination off
set confirm off
set architecture arm
target remote {remote}
hbreak *{event:#x}
commands
silent
printf "DosSrv %d\\n", $r1
continue
end
hbreak *{result:#x}
commands
silent
printf "DSClient %d %d\\n", $r0, **(int **)($sp+8)
continue
end
continue
"""


def wait_for(processes, condition, timeout, description):
	deadline = time.monotonic() + timeout
	while time.monotonic() < deadline:
		for process in processes:
			if process.poll() is not None:
				raise RuntimeError(f"{process.args[0]} exited with {process.returncode}")
		if condition():
			return
		time.sleep(0.1)
	raise TimeoutError(description)


def stop(process):
	if process.poll() is None:
		os.killpg(process.pid, signal.SIGTERM)
		try:
			process.wait(timeout=10)
		except subprocess.TimeoutExpired:
			os.killpg(process.pid, signal.SIGKILL)
			process.wait()


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("flash", type=Path)
	parser.add_argument("--inspect", action="store_true", help="Keep S60 running with a stdio monitor for icon and profile checks")
	args = parser.parse_args()
	event, result = breakpoint_addresses(args.flash.read_bytes())
	root = Path("build/audio")
	root.mkdir(exist_ok=True)
	remote = root / "accessory.gdb"
	control = root / "accessory.sock"
	trace = root / "accessory-trace.log"
	commands = root / "accessory.cmd"
	with ExitStack() as cleanup:
		for path in (remote, control):
			if path.exists():
				parser.error(f"Socket already exists: {path}")
			cleanup.callback(path.unlink, missing_ok=True)
		commands.write_text(trace_commands(remote, event, result))
		cmd = ["tools/run.sh", args.flash, root / "boot.log", "--accessory", "headset-stereo",
			"--qemu-monitor", f"unix:{control},server=on,wait=off", "--", "-S", "-gdb", f"unix:{remote},server=on,wait=off"]
		if args.inspect:
			cmd.extend(["-monitor", "stdio"])
		log = None if args.inspect else cleanup.enter_context((root / "emu.log").open("w"))
		emu = subprocess.Popen(cmd, start_new_session=True, stdout=log, stderr=subprocess.STDOUT)
		cleanup.callback(stop, emu)
		wait_for([emu], lambda: remote.exists() and control.exists(), 20, "Starting QEMU")
		monitor = cleanup.enter_context(socket.socket(socket.AF_UNIX))
		monitor.settimeout(5)
		monitor.connect(str(control))
		read_prompt(monitor)
		output = cleanup.enter_context(trace.open("w"))
		gdb = subprocess.Popen(["arm-none-eabi-gdb", "-nx", "-batch", "-x", commands],
			start_new_session=True, stdout=output, stderr=subprocess.STDOUT)
		cleanup.callback(stop, gdb)
		wait_for([emu, gdb], lambda: "DSClient 0 2\n" in trace.read_text(), 900, "Stereo at boot")
		if os.environ.get("SIMBA_SIM") == "virtual":
			if "SIM: open 0 pin 0" not in (root / "boot.log").read_text(errors="replace"):
				raise RuntimeError("Virtual SIM unavailable")
			print("PASS virtual SIM ready", flush=True)
		print("PASS stereo at boot", flush=True)
		for profile, mode in [("none", 0), ("headset-mono", 2), ("none", 0), ("headset-stereo", 2), ("none", 0)]:
			offset = trace.stat().st_size
			plug(monitor, profile)

			def received():
				lines = trace.read_bytes()[offset:].decode().split("\n")[:-1]
				events = [line for line in lines if line.startswith("DosSrv ")]
				if not events:
					return False
				if events != [f"DosSrv {mode}"]:
					raise RuntimeError(lines)
				for line in lines[lines.index(events[0]) + 1:]:
					if line.startswith("DSClient "):
						if line != f"DSClient 0 {mode}":
							raise RuntimeError(lines)
						return True
				return False

			wait_for([emu, gdb], received, 30, f"{profile} mode {mode}")
			print(f"PASS {profile} DosSrv and DSClient mode {mode}", flush=True)
		if args.inspect:
			print("Use the QEMU monitor for manual checks. Type quit to finish.", flush=True)
			emu.wait()


if __name__ == "__main__":
	main()
