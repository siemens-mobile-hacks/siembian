"""Isolate history rounding in the 0801 bass fixture at 48 kHz."""
import math

import numpy as np


def sweep(level):
	angle = 0
	table = [round(level * math.sin(i * math.pi / 32)) for i in range(64)]
	for hz in (30, 60, 120):
		step = (hz << 32) // 48000
		for _ in range(4800):
			yield table[(angle >> 26) & 63]
			angle += step


def process(samples, bits, order):
	# The reference keeps exactly the same Q13 input and Q15 coefficients.
	x1 = x2 = y1 = y2 = e1 = e2 = 0
	extra = bits - 16 if bits else 0
	out = []
	for sample in samples:
		x = (sample * 8224 + 4096) >> 13
		acc = ((32767*x - 65026*x1 + 32261*x2) << extra) + 65280*y1 - 32514*y2
		if order == 1:
			acc += e1
		elif order == 2:
			acc += 2*e1 - e2
		if bits:
			y = (acc + 16384) >> 15
			if not -(32768 << extra) <= y < (32768 << extra):
				raise ValueError("History overflow")
			e2, e1 = e1, acc - (y << 15)
		else:
			y = acc / 32768
		x2, x1, y2, y1 = x1, x, y1, y
		out.append(y / (1 << extra))
	return np.floor(np.array(out) + 0.5)


def peaks(samples):
	window = samples.reshape(3, 4800)[:, 1920:4320]
	return np.ptp(window, axis=1) / 2


impulse = [12000] + [0]*11999
modes = ((16, 0), (20, 0), (24, 0), (28, 0), (32, 0), (16, 1), (16, 2))
tails = {mode: max(abs(process(impulse, *mode)[-2400:])) for mode in modes}
for level in (4096, 256, 32):
	signal = list(sweep(level))
	ref = process(signal, 0, 0)
	print(f"Input {level}, reference peaks {peaks(ref)}")
	print("bits order   30 Hz   60 Hz  120 Hz   RMS error   tail peak")
	for bits, order in modes:
		actual = process(signal, bits, order)
		if (level, bits, order) == (4096, 16, 0):
			np.testing.assert_equal(peaks(actual), [11660.5, 8541.5, 5736])
		db = 20 * np.log10(peaks(actual) / peaks(ref))
		rms = np.sqrt(np.mean((actual - ref)**2))
		tail = tails[bits, order]
		print(f"{bits:4} {order:5}", *(f"{v:+7.3f}" for v in db), f"{rms:11.3f} {tail:11.0f}")

noise = np.random.default_rng(801).integers(-2048, 2049, 48000).tolist() + [0]*12000
ref = process(noise, 0, 0)
print("Noise then silence: bits order   RMS error   tail peak")
for bits, order in modes:
	actual = process(noise, bits, order)
	rms = np.sqrt(np.mean((actual[:48000] - ref[:48000])**2))
	print(f"{bits:26} {order:5} {rms:11.3f} {max(abs(actual[-2400:])):11.0f}")
