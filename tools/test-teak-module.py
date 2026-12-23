"""Check the contiguous program image expected by the RAM module loader."""
from struct import pack
from unittest.mock import patch

from teak_module import assemble_modules, program


def main():
	first = pack("<5H", 0, 0x1a60, 2, 0x5e1a, 0x1a64)  # mov 0x1a64, a0l
	second = pack("<4H", 0, 0x1a62, 1, 0x4580)  # ret
	end = pack("<2H", 2, 0)
	assert program(first + second + end) == (0x1a60, [0x5e1a, 0x1a64, 0x4580])
	full = pack("<3H", 0, 0x1a59, 1024) + bytes(2048)
	assert program(full + end) == (0x1a59, [0] * 1024)
	assert program(pack("<4H", 0, 0x1fbf, 1, 0x4580) + end) == (0x1fbf, [0x4580])
	for bad in (first + second, first + end + end, first + first + end,
			pack("<4H", 0, 0x1a58, 1, 0x4580) + end,
			pack("<5H", 0, 0x1fbf, 2, 0, 0x4580) + end,
			full + pack("<4H", 0, 0x1e59, 1, 0x4580) + end,
			first + pack("<4H", 0, 0x1a63, 1, 0x4580) + end,
			pack("<4H", 1, 0x1a62, 1, 0x4580) + end, first[:-1], end):
		try:
			program(bad)
		except ValueError:
			continue
		raise AssertionError(f"Accepted invalid module {bad.hex()}")
	with patch("teak_module.assemble", side_effect=[(0x1a60, [1, 2]), (0x1a61, [3])]):
		try:
			assemble_modules(["first.teak.asm", "second.teak.asm"], ".")
		except SystemExit as error:
			assert "overlaps first.teak" in str(error)
		else:
			raise AssertionError("Overlapping JTab handlers accepted")
	print("PASS TEAKlite contiguous PLOAD, malformed containers and overlapping modules")


if __name__ == "__main__":
	main()
