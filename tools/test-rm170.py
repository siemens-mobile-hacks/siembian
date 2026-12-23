import argparse
import os
from pathlib import Path
import select
import subprocess
import time


def check(process, test):
	markers = {
		"bt": [b"Blocked H4 queue and timeout OK", b"BRF6150 v007 OK", b"BRF6150 v007 OK", b"Bluetooth result 0"],
		"rofs": [b"ROFS PASS"],
	}
	data = bytearray()
	deadline = time.monotonic() + 90
	while time.monotonic() < deadline:
		if not select.select([process.stdout], [], [], 1)[0]:
			continue
		chunk = os.read(process.stdout.fileno(), 4096)
		if not chunk:
			break
		data.extend(chunk)
		lines = data.split(b"\n")[:-1]
		if any(line.startswith((b"Cannot start ", b"ROFS FAIL")) for line in lines):
			break
		if any(line.startswith((b"ROFS PASS", b"Bluetooth result ")) for line in lines):
			break
	lines = iter(data.splitlines())
	for marker in markers[test]:
		if marker not in lines:
			raise RuntimeError(data[-1024:])
	print(f"PASS {test}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("test", choices=["bt", "rofs"])
	args = parser.parse_args()
	cmd = [Path(__file__).with_name("run.sh"), args.fullflash, "stdio", "--accessory", "data-cable"]
	process = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
	try:
		check(process, args.test)
	finally:
		process.terminate()
		process.wait(timeout=10)


if __name__ == "__main__":
	main()
