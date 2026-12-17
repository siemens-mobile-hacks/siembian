from pathlib import Path
import os
import signal
import subprocess
import time

out = Path("build/simcheck")
rom = Path("baseport/siemens/rom")
flash = out.with_suffix(".bin")
serial = out.with_suffix(".log")


def build():
	fs = "symbian/oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/group"
	start = "baseport/drivers/s60start"
	subprocess.run(["python3", "tools/mmpbuild.py", "build", "-I", "baseport/siemens", "-I", fs,
		"baseport/siemens/isi.mmp", f"{start}/s60start.mmp", f"{start}/simstore.mmp",
		"baseport/drivers/isi/test/history.mmp"], check=True)
	oby = (rom / "textshell.oby").read_text().splitlines()
	oby[0] = f"romname={out}.img"
	system = (rom / "system.oby").read_text().replace("/e32strt.exe", "/s60start.exe")
	isi = next(line for line in (rom / "hybrid.oby").read_text().splitlines() if "_sg2_isi.dll" in line)
	oby.extend([system, isi, r"file= build/epoc32/release/armv5/urel/simstore.exe \sys\bin\simstore.exe"])
	source = out.with_suffix(".oby")
	source.write_text(("\n".join(oby) + "\n").replace("/eshell.exe", "/isihistorytest.exe"))
	subprocess.run(["build/hosttools/rombuild", f"-logfile={out}-rom.log", source], check=True)
	subprocess.run(["python3", "tools/mkflash.py", os.environ["SIMBA_BASE_FULLFLASH"], out.with_suffix(".img"),
		flash, "--flash-size", "0x4000000", "--rom-size", "0x2F80000"], check=True)


def boot(profile, expected, locked=False):
	serial.write_text("")
	command = ["tools/run.sh", flash, serial, "--rw"]
	short = {"even": "001010123456", "odd": "0010101234567"}
	if profile:
		command.extend(["--sim-imsi", short.get(profile, "00101012345678" + profile)])
	if profile == "even":
		storage = Path("build/simcheck-sms.json")
		with storage.open("wb") as stream:
			subprocess.run(["python3", "baseport/drivers/isi/test/sms_fixture.py", "--refresh"], stdout=stream, check=True)
		command.extend(["--sim-storage", storage])
	if locked:
		command.extend(["--sim-pin1", "1234"])
	env = dict(os.environ, SIMBA_SIM="virtual" if profile else "none")
	with Path("build/simcheck-emu.log").open("wb") as log:
		process = subprocess.Popen(command, env=env, start_new_session=True, stdout=log, stderr=log)
		try:
			deadline = time.monotonic() + 40
			while time.monotonic() < deadline:
				output = serial.read_text(errors="replace")
				if "regression result" in output or "FAULT:" in output or process.poll() is not None:
					break
				time.sleep(0.1)
			if ("ISI history regression result 0" not in output or f"sim history reply {expected} locked={int(locked)}" not in output.lower()
					or "SIM history:" in output):
				raise RuntimeError(output[-600:])
			if profile in short and f"SIM identity {profile}" not in output:
				raise RuntimeError("Unexpected short EF_IMSI encoding")
			print(profile or "absent", "locked" if locked else "boot", expected, flush=True)
		finally:
			try:
				os.killpg(process.pid, signal.SIGTERM)
			except ProcessLookupError:
				pass
			process.wait(timeout=10)


if __name__ == "__main__":
	build()
	boot("1", "13 2b")
	boot("1", "12 2a")
	boot("", "13 06")
	boot("1", "12 2a", True)
	boot("2", "13 2b", True)
	boot("2", "12 2a")
	boot("1", "12 2b", True)
	boot("1", "12 2a")
	for profile in "3456":
		boot(profile, "13 2b")
	boot("1", "12 2b")
	boot("2", "13 2b")
	boot("even", "13 2b")
	boot("odd", "13 2b")
	boot("odd", "12 2a")
	boot("even", "12 2b")
