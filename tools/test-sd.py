import argparse
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def build_rom(root, flash):
	subprocess.run([sys.executable, "tools/mmpbuild.py", "build", "-I", "baseport/siemens",
		"baseport/siemens/test/sdtest.mmp"], check=True)
	image = root / "test.img"
	oby = root / "test.oby"
	lines = Path("build/rom/textshell.oby").read_text().splitlines()
	rom_size = next(line.split("=")[1] for line in lines if line.startswith("romsize="))
	lines[0] = f"romname={image}"
	oby.write_text("\n".join(lines).replace("/eshell.exe", "/sdtest.exe") + "\n")
	subprocess.run(["build/hosttools/rombuild", f"-logfile={root}/rom.log", oby], check=True)
	subprocess.run([sys.executable, "tools/mkflash.py", flash, image, root / "test.bin",
		"--flash-size", str(flash.stat().st_size), "--rom-size", rom_size], check=True)


def make_card(root, name):
	image = root / f"{name}.img"
	subprocess.run(["mkfs.fat", "-C", "-F", "16", "-n", name.upper(), image, "65536"], check=True)
	files = {"probe.txt": name, f"{name}.txt": name}
	if name == "second":
		files = {"decoy.txt": "wrong", **files}
	for filename, data in files.items():
		subprocess.run(["mcopy", "-i", image, "-", "::" + filename], input=data.encode(), check=True)
	return image


def exercise(process, root, first, second):
	with socket.socket(socket.AF_UNIX) as control, control.makefile("rb") as stream:
		control.settimeout(10)
		deadline = time.monotonic() + 180
		while not (root / "qmp").exists():
			if process.poll() is not None or time.monotonic() > deadline:
				raise RuntimeError("QMP unavailable")
			time.sleep(0.05)
		control.connect(str(root / "qmp"))
		json.loads(stream.readline())

		def command(name, **args):
			control.sendall((json.dumps({"execute": name, "arguments": args}) + "\n").encode())
			while True:
				reply = json.loads(stream.readline())
				if "error" in reply:
					raise RuntimeError(reply)
				if "return" in reply:
					return reply["return"]

		def insert(value):
			command("qom-set", path="/machine/peripheral/SD_SLOT", property="inserted", value=value)

		command("qmp_capabilities")
		insert(False)
		command("cont")
		log = root / "serial"
		seen = 0
		while process.poll() is None and time.monotonic() < deadline:
			time.sleep(0.05)
			lines = log.read_bytes().split(b"\n")[:-1]
			for line in lines[seen:]:
				if not line.startswith(b"SD "):
					continue
				event = line.strip().decode()
				print(event, flush=True)
				if event == "SD insert":
					insert(True)
				elif event == "SD remove":
					insert(False)
				elif event in ("SD swap", "SD restore"):
					image = second if event == "SD swap" else first
					insert(False)
					error = command("human-monitor-command", **{"command-line": f'change sd0 "{image}" raw'})
					if error:
						raise RuntimeError(error)
					insert(True)
				elif event == "SD result 0":
					command("quit")
					process.wait(timeout=10)
					return
				else:
					raise RuntimeError(event)
			seen = len(lines)
		raise RuntimeError(log.read_bytes()[-512:])


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("fullflash", type=Path)
	parser.add_argument("--rm170", action="store_true", help="use a fullflash built with --rm170-sd")
	args = parser.parse_args()
	with tempfile.TemporaryDirectory() as directory:
		root = Path(directory)
		if args.rm170:
			shutil.copyfile(args.fullflash, root / "test.bin")
		else:
			build_rom(root, args.fullflash)
		first = make_card(root, "first")
		second = make_card(root, "second")
		cmd = ["tools/run.sh", root / "test.bin", root / "serial", "--rw", "--sdcard", first,
			"--", "-S", "-qmp", f"unix:{root}/qmp,server=on,wait=off"]
		with subprocess.Popen(cmd) as process:
			try:
				exercise(process, root, first, second)
			finally:
				if process.poll() is None:
					process.kill()
		for image, expected in ((first, b"first"), (second, b"stored")):
			if subprocess.check_output(["mtype", "-i", image, "::probe.txt"]) != expected:
				raise RuntimeError(f"Unexpected data on {image.name}")
			subprocess.run(["fsck.fat", "-n", image], check=True)
		if subprocess.check_output(["mtype", "-i", first, "::first.txt"]) != b"first":
			raise RuntimeError("Write through a stale file handle reached the replacement card")
		print("PASS SD insertion, removal, reinsertion, idle swap, write and stale handle")


if __name__ == "__main__":
	main()
