"""Screen stock 0801 JTab settings against the first 48 kHz EQ profile."""
import itertools
import math


sections = [
	(16384, -16756, -32640, 16661, 32514, 16852),
	(9235, -28502, -32266, 28196, 31793, 28834),
	(9183, -29912, -30710, 27491, 29091, 32758),
	(8192, -24952, -23794, 23310, 20642, 32760),
	(8192, 5086, 5720, 5376, 11426, 32760),
]
tones = (0, 30, 60, 180, 240, 880, 3500, 10000, 16000)


def signal(level):
	table = [round(level * math.sin(i * math.pi / 32)) for i in range(64)]
	angle = 0
	samples = []
	for hz in tones:
		step = (hz << 32) // 48000
		for _ in range(4800):
			samples.append(table[(angle >> 26) & 63])
			angle += step
	samples[960] = 12000
	return samples


def dither(seed=0x1f123bb5):
	# P:0F02, one generator shared by jobs 64 and 65.
	hi, lo = seed >> 16, seed & 65535
	while True:
		value = hi + 2 * 0x78b7 * (lo - 65536 if lo >= 32768 else lo)
		hi, lo = value >> 16, value & 65535
		yield lo


def cascade(samples, chain, rounded=True):
	for scale, b1, a1, b2, a2, b0 in chain:
		out = []
		x1 = x2 = y1 = y2 = 0
		for sample in samples:
			x = (sample * scale + 4096) >> 13 if rounded else sample * scale / 8192
			if not -32768 <= x <= 32767:
				raise OverflowError("Input scale overflow")
			acc = b0*x + 2*b1*x1 + b2*x2 - 2*a1*y1 - a2*y2
			y = (acc + 16384) >> 15 if rounded else acc / 32768
			x2, x1, y2, y1 = x1, x, y1, y
			out.append(y)
		if max(out) > 32767 or min(out) < -32768:
			raise OverflowError("Stage overflow")
		samples = out
	return samples


def trial(generator, mask, quiet):
	samples = signal(4096)
	if quiet:
		samples = [int(x / 16) for x in samples]
	sides = [samples, [0] * len(samples)]
	if mask:
		for start in range(0, len(samples), 320):
			for side in sides:
				for i in range(start, start + 320):
					word = next(generator)
					side[i] += -(word & mask) if word & 128 else word & mask
	return [cascade(side, sections) for side in sides]


def permutations():
	for order in itertools.permutations(range(3)):
		for zeros in itertools.permutations(range(3)):
			chain = []
			for i, j in zip(order, zeros):
				scale, b1, _, b2, _, b0 = sections[j]
				chain.append((scale, b1, sections[i][2], b2, sections[i][4], b0))
			yield (order, zeros), chain + sections[3:]


def shelves():
	for k in (32, 64, 128, 256, 512, 1024, 2048, 4096, 8192):
		for m in (2, 3, 4, 6, 8):
			if k*m > 32768:
				continue
			boost = (8192, -16384+k*m//2, -16384+k//2, 0, 0, 32767)
			cut = (8192, -16384+k//2, -16384+k*m//2, 0, 0, 32767)
			yield (k, m), [boost, *sections, cut]


def coefficients():
	# Preserve the DC numerator while varying the pole damping and zero pair.
	for da, db in itertools.product(range(-3, 4), repeat=2):
		for scale in (16383, 16384, 16385):
			yield (scale, da, db), [(scale, -16756 + db, -32640 + da,
				16661 - 2*db, 32514 - 2*da, 16852), *sections[1:]]


def screen():
	import numpy as np

	def amplitudes(x):
		windows = np.reshape(x, (-1, 4800))[1:, 1920:4320]
		return abs(np.fft.rfft(windows, n=4800)[range(8), np.array(tones[1:]) // 10])

	samples = signal(4096)
	ref = np.array(cascade(samples, sections, False))

	def measure(output):
		gain = 20 * np.log10(amplitudes(output) / amplitudes(ref))
		rms = np.sqrt(np.mean((output[4800:] - ref[4800:])**2))
		return float(max(abs(gain))), float(rms), max(map(abs, output[3840:4800]))

	for family in (permutations, shelves, coefficients):
		cases = []
		overflows = 0
		for name, chain in family():
			try:
				gain, rms, tail = measure(cascade(samples, chain))
				cases.append((gain, rms, tail, name))
			except OverflowError:
				overflows += 1
		print(f"{family.__name__}: {len(cases)} completed, {overflows} overflowed")
		for gain, rms, tail, name in dict.fromkeys((min(cases), min(cases, key=lambda row: row[1]))):
			print(f"{name} max error {gain:.3f} dB, RMS {rms:.2f}, tail {tail}")

	masks = []
	for mask in range(128):
		left, right = trial(dither(), mask, False)
		gain, rms, tail = measure(left)
		noise = np.sqrt(np.mean(np.square(right)))
		masks.append((gain, mask, noise, rms))
	for gain, mask, noise, rms in sorted(masks):
		if mask & (mask + 1) == 0 or gain <= 0.1 or gain == min(masks)[0]:
			print(f"Mask {mask}: max error {gain:.3f} dB, RMS {rms:.2f}, silent channel RMS {noise:.2f}")
	print(f"Masks within 0.1 dB: {sum(g <= 0.1 for g, *_ in masks)}")
	retest = {mask for gain, mask, _, _ in masks if gain <= 0.1}
	for mask in sorted(retest | {7, 31, 63}):
		gen = dither()
		for quiet in (False, True):
			errors, floors = [], []
			for _ in range(8):
				left, right = trial(gen, mask, quiet)
				errors.append(measure(np.array(left) * (16 if quiet else 1))[0])
				floors.append(np.sqrt(np.mean(np.square(right))))
			print(f"Mask {mask}, level {256 if quiet else 4096}: max errors {min(errors):.3f}..{max(errors):.3f} dB, "
				f"silent channel RMS {min(floors):.2f}..{max(floors):.2f}")


if __name__ == "__main__":
	screen()
