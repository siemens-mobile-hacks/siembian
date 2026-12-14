"""Run a TextShell guest audio regression."""
from pathlib import Path
import subprocess
import sys
import time


def run_guest(directory):
	serial = directory / "boot.log"
	cmd = ["tools/run.sh", directory / "test.bin", serial, "--rw"]
	with (directory / "emu.log").open("w") as log:
		process = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
		try:
			deadline = time.monotonic() + 90
			while process.poll() is None and time.monotonic() < deadline:
				if serial.exists():
					output = serial.read_text(errors="replace")
					if "Audio script regression result " in output or "FAULT:" in output:
						break
				time.sleep(0.1)
		finally:
			process.terminate()
			process.wait(timeout=10)
	output = serial.read_text(errors="replace")
	if "Audio script regression result 0" not in output.splitlines() or "FAULT:" in output:
		raise RuntimeError(output[-1024:])
	print(next(line for line in output.splitlines() if "regression result" in line))


if __name__ == "__main__":
	run_guest(Path(sys.argv[1]))
