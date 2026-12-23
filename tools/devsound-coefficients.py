import math


def coefficients(phases, cutoff):
	for phase in range(phases):
		taps = []
		for tap in range(16):
			x = math.pi * (tap - 8 + phase / phases)
			sinc = math.sin(x * cutoff) / x if x else cutoff
			taps.append(sinc * (1 + math.cos(x / 8)))
		scale = 16384 / sum(taps)
		values = [round(x * scale) for x in taps]
		values[values.index(max(values))] += 16384 - sum(values)
		if sum(map(abs, values)) >= 65536:
			raise ValueError("Coefficient sum exceeds signed 32-bit PCM16 accumulator range")
		print("\t{", ", ".join(map(str, values)), "},")


for phases, cutoff in [(3, 1), (160, 1), (147, 147 / 160), (441, 1)]:
	print(f"static const TInt16 KPhases{phases}[][KTaps] = {{")
	coefficients(phases, cutoff)
	print("};")
