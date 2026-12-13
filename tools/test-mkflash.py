from pathlib import Path
import subprocess
import sys
import tempfile


def main():
	with tempfile.TemporaryDirectory() as directory:
		root = Path(directory)
		base = root / "base.bin"
		rom = root / "rom.bin"
		output = root / "out.bin"
		rom.write_bytes(b"ROM")
		flash = bytearray(b"\xff" * 0x4000000)
		flash[:4] = b"BOOT"
		flash[0x3f40000:] = b"E" * 0xc0000
		for block, name in [(0x3000000, b"FFS_0"), (0x3700000, b"FFS_1"), (0x3ec0000, b"FFS_2")]:
			flash[block] = 0
			flash[block + 0x3ffe0:block + 0x3ffe8] = name + b"\0" * 3
			flash[block + 0x3ffec] = 0xf0

		for start, last_name, state in (
			(0x3000000, None, 0xff), (0x3700000, None, 0xff),
			(0x3700000, b"FFS_C", 0xf0), (0x3700000, b"OTHER", 0xc0),
			(0x3700000, b"FFS_0", 0x00), (0x3700000, b"\xff" * 8, 0xff),
		):
			if last_name:
				flash[0x3f00000] = 0
				flash[0x3f3ffe0:0x3f3ffe8] = last_name.ljust(8, b"\0")
				flash[0x3f3ffec] = state
			base.write_bytes(flash)
			subprocess.run([sys.executable, Path(__file__).with_name("mkflash.py"), base, rom, output,
				"--flash-size", "0x4000000", "--rom-size", str(start - 0x80000)], check=True)
			result = output.read_bytes()
			assert result[:0x80000] == flash[:0x80000]
			assert result[0x3f40000:] == flash[0x3f40000:]
			expected = flash[start:0x3f40000] if last_name else b"\xff" * (0x3f40000 - start)
			assert result[start:0x3f40000] == expected
			assert base.read_bytes() == flash

		alias = root / "alias.bin"
		alias.symlink_to(base)
		run = subprocess.run([sys.executable, Path(__file__).with_name("mkflash.py"), base, rom, alias,
			"--flash-size", "0x4000000", "--rom-size", "0x3680000"], capture_output=True)
		assert run.returncode and base.read_bytes() == flash
		print("PASS stock FFS conversion and C: preservation")


if __name__ == "__main__":
	main()
