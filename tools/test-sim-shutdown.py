import re
import sys
from pathlib import Path


SIM_SUPPLY = 0x10
SIM_RST = 0x20
SIM_DMAE_OK = 0x01
DISABLED = {"SIM_CON": 0, "SIM_DMAE": 0, "SIM_IMSC": 0, "SIM_IRQEN": 0}
WRITE = re.compile(r"WRITE\[\d+\] [0-9A-F]+: ([0-9A-F]+) \((PMIC_SUPPLY_ENABLE_1|SIM_\w+)\)")


def check_shutdown(trace):
	state = {}
	supply = None
	dma_used = False
	reset_released = False
	sessions = []
	instructions = set()
	for line in trace:
		match = WRITE.search(line)
		if not match:
			continue
		value = int(match[1], 16)
		reg = match[2]
		if reg == "SIM_INS":
			if not (state.get("SIM_DMAE", 0) & SIM_DMAE_OK):
				raise ValueError(f"SIM DMA disabled at INS {value:#x}")
			instructions.add(value)
			continue
		if reg in DISABLED:
			if len(sessions) == 2 and value:
				raise ValueError(f"{reg} re-enabled after failed activation")
			state[reg] = value
			if reg == "SIM_CON" and (value & SIM_RST):
				if supply is None or not (supply & SIM_SUPPLY):
					raise ValueError("SIM reset released without power")
				reset_released = True
			if reg == "SIM_DMAE" and value:
				if not (state.get("SIM_CON", 0) & SIM_RST):
					raise ValueError("SIM DMA enabled while reset asserted")
				dma_used = True
			continue
		if reg != "PMIC_SUPPLY_ENABLE_1":
			continue

		if supply is None:
			if value & SIM_SUPPLY:
				raise ValueError("Missing initial SIM power-off state")
			supply = value
			continue
		changed = supply ^ value
		supply = value
		if not (changed & SIM_SUPPLY):
			continue
		if changed != SIM_SUPPLY:
			raise ValueError("SIM power transition changed another supply")
		if supply & SIM_SUPPLY:
			continue
		if not reset_released:
			raise ValueError("SIM powered down before reset release")
		if state != DISABLED:
			raise ValueError(f"SIM still enabled at power-off: {state}")
		sessions.append(dma_used)
		reset_released = False
		dma_used = False

	if not {0xA4, 0x1C0} <= instructions:
		raise ValueError("Missing SELECT or GET RESPONSE before reactivation")
	if sessions != [True, False]:
		raise ValueError(f"Expected DMA only during the first of two activations, got {sessions}")
	if supply & SIM_SUPPLY:
		raise ValueError("SIM re-enabled after failed activation")


if __name__ == "__main__":
	with Path(sys.argv[1]).open(errors="replace") as trace:
		check_shutdown(trace)
	print("SIM power-off checks passed")
