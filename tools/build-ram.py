#!/usr/bin/env python3
"""Build a preloader89 TextShell image for the 16 MiB EL71."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

import mmpbuild


def substitute(layout, original, replacement):
	if layout.count(original) != 1:
		raise SystemExit(f"Unexpected TextShell layout for {original}")
	return layout.replace(original, replacement)


parser = argparse.ArgumentParser(description=__doc__)
mode = parser.add_mutually_exclusive_group()
for option, description in (
	("wfi", "replace light sleep with WFI for comparison"),
	("refresh-only", "keep SDRAM self-refresh without CGU changes"),
	("cgu-only", "keep CGU changes without SDRAM self-refresh"),
	("preload-cgu", "read CGU_CON2 before SDRAM self-refresh"),
	("warm-cgu", "invalidate the CGU DTLB entry before reading CGU_CON2"),
	("cold-cgu", "invalidate the CGU DTLB entry after reading CGU_CON2"),
):
	mode.add_argument("--" + option, action="store_const", dest="mode", const=option, help=description)
args = parser.parse_args()
os.chdir(mmpbuild.ROOT)
os.environ["BOARD"] = "siemens-el71"
subprocess.run(["tools/build-bootstrap.sh", "--ram"], check=True)
eka = Path(mmpbuild.KERNELHWSRV) / "kernel/eka"
subprocess.run([sys.executable, "tools/mmpbuild.py", "export", eka / "bld.inf", "baseport/siemens/bld.inf"], check=True)
subprocess.run([sys.executable, "tools/mmpbuild.py", "extension", eka / "bld.inf"], check=True)
kernel = mmpbuild.Mmp(str(eka / "kernel/ekern.mmp"), ["baseport/siemens"])
mmpbuild.build_mmp(kernel, False)
rom = Path("build/rom")
rom.mkdir(exist_ok=True)
source = Path("baseport/siemens/rom")
layout = (source / "textshell.oby").read_text() + (source / "system.oby").read_text()
layout = substitute(layout, "sg2.img", "sg2-ram.img")
layout = substitute(layout, "bootstrap.bin", "bootstrap-ram.bin")
layout = substitute(layout, "romsize=0x02F80000", "romsize=0x00200000")
for path in ("baseport/pmb8876/kapmb8876.mmp", "baseport/siemens/ecust.mmp"):
	mmp = mmpbuild.Mmp(path, ["baseport/siemens"])
	mmp.macros.append("SIMBA_RAM_BOOT")
	if args.mode:
		mmp.macros.append("SIMBA_RAM_" + args.mode.upper().replace("-", "_"))
	name = mmp.target
	mmp.target = name.replace(".dll", "_ram.dll")
	mmpbuild.build_mmp(mmp, False, mmpbuild.BUILD)
	layout = substitute(layout, "build/epoc32/release/armv5/urel/" + name, "build/urel/" + mmp.target)

excluded = ("mednor.pdd", "sieffs.fsy", "epbussd.dll", "epbusv.dll", "emmcptn.dll", "medmmc.pdd")
layout = "".join(line for line in layout.splitlines(True) if not any(name in line for name in excluded))
layout = substitute(layout, str(source / "estart.txt"), str(source / "estart-ram.txt"))
check = mmpbuild.Mmp(str(source / "ramcheck.mmp"), ["baseport/siemens"])
mmpbuild.build_mmp(check, False, mmpbuild.BUILD)
(rom / "autoexec.bat").write_bytes(b"ramcheck.exe\r\n")
layout += r"file= build/urel/ramcheck.exe \sys\bin\ramcheck.exe" + "\n"
layout += r"data= build/rom/autoexec.bat \autoexec.bat" + "\n"
(rom / "ram.oby").write_text(layout)
subprocess.run(["build/hosttools/rombuild", "-logfile=build/rom/ram.log", "build/rom/ram.oby"], check=True)
