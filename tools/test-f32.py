import argparse
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile
import time


F32 = Path("symbian/oss.FCL.sf.os.kernelhwsrv/kerneltest/f32test")


def build_image(root, base, test):
	board = subprocess.check_output(["sh", "-ec",
		'. tools/board.sh; echo "$IMAGE_NAME $FLASH_SIZE $ROM_SIZE"'], text=True)
	image_name, flash_size, rom_size = board.split()
	if base.stat().st_size != int(flash_size, 0):
		raise SystemExit(f"Expected a {flash_size} byte fullflash for {image_name}")
	if Path("build/bootstrap/board").read_text().strip() != image_name:
		raise SystemExit(f"Rebuild the bootstrap for {image_name} with tools/build-bootstrap.sh")

	subprocess.run([sys.executable, "tools/mmpbuild.py", "build", "-I", "baseport/siemens",
		F32 / "group" / f"{test}.mmp"], check=True)
	image = root / "test.img"
	flash = root / "test.bin"
	oby = root / "test.oby"
	batch = root / "autoexec.bat"
	batch.write_bytes(f"{test}.exe C:\r\n".encode())
	lines = Path("build/rom/textshell.oby").read_text().splitlines()
	lines[0] = f"romname={image}"
	if f"romsize={rom_size}" not in lines:
		raise SystemExit(f"Rebuild TextShell for {image_name} with tools/build-rom.sh")
	lines.append(fr"file= build/epoc32/release/armv5/urel/{test}.exe \sys\bin\{test}.exe")
	lines.append(fr"data= {batch} \autoexec.bat")
	if test == "t_rdsect":
		lines.append(fr"data= {F32}/server/t_rdsect.txt \test\t_rdsect.txt")
	if test == "t_file":
		lines.append(fr"data= {F32}/server/t_file.cpp \test\t_file.cpp")
	oby.write_text("\n".join(lines) + "\n")
	subprocess.run(["build/hosttools/rombuild", f"-logfile={root}/rombuild.log", oby], check=True)
	subprocess.run([sys.executable, "tools/mkflash.py", base, image, flash,
		"--flash-size", flash_size, "--rom-size", rom_size], check=True)
	return flash


def check_test(stream, test):
	success = f"RTEST: SUCCESS : {test.upper()} test completed O.K.".encode()
	deadline = time.monotonic() + 300
	pending = b""
	drive_seen = False
	while True:
		remaining = deadline - time.monotonic()
		if remaining <= 0 or not select.select([stream], [], [], remaining)[0]:
			raise SystemExit(f"{test} timed out")
		chunk = os.read(stream.fileno(), 4096)
		if not chunk:
			raise SystemExit(f"Emulator stopped before {test} completed")
		sys.stdout.buffer.write(chunk)
		sys.stdout.buffer.flush()
		*lines, pending = (pending + chunk).split(b"\n")
		for line in lines:
			line = line.rstrip(b"\r")
			if b" : FAIL :" in line or b"FAULT:" in line:
				raise SystemExit(1)
			if line.startswith(b"CLP="):
				drive_seen = line == b"CLP=C:"
			if line.startswith(b"RTEST: SUCCESS"):
				if line != success or not drive_seen:
					raise SystemExit(f"Unexpected result for {test} on C: {line!r}")
				return


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("test", choices=["t_rename", "t_dirs", "t_rdsect", "t_file"])
	args = parser.parse_args()
	with tempfile.TemporaryDirectory() as directory:
		root = Path(directory)
		flash = build_image(root, args.fullflash, args.test)
		cmd = [Path(__file__).with_name("run.sh"), flash, "stdio"]
		with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
			try:
				check_test(process.stdout, args.test)
			finally:
				process.terminate()
				try:
					process.wait(timeout=10)
				except subprocess.TimeoutExpired:
					process.kill()
					raise


if __name__ == "__main__":
	main()
