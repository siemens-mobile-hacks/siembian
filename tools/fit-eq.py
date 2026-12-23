"""Reproduce the two offline five-band fits in .memory/dsp-equalizer.md with NumPy."""
from collections import Counter
from itertools import product

import numpy as np


def response(words):
	return np.polynomial.polynomial.polyval(z, words)


def fit(profile):
	pass_basis = [b * (1 - z**2) / response(d) for b, d in zip(B, poles)]
	low_basis = [z * (2*c * (1 - (2*a - 1)*z) + 4*b*b*z) / response(d)
		for a, b, c, d in zip(A, B, C, poles)]
	target = 1 + profile @ pass_basis
	arm = np.column_stack(pass_basis[:2] + low_basis[:2])
	gains = np.r_[profile[:2], 0., 0.]
	den = np.prod([response(d) for d in poles[2:]], axis=0)
	dsp = z[:, None] ** np.arange(7) / den[:, None]
	num = np.convolve(np.convolve(poles[2], poles[3]), poles[4])
	for _ in range(10):
		low = 1 + arm @ gains
		high = response(num) / den
		error = 1 - low * high / target
		if max(abs(error)) < 1e-10:
			return gains, num, target, arm
		jac = np.column_stack([dsp * low[:, None], arm * high[:, None]]) / target[:, None]
		step = np.linalg.lstsq(np.vstack([jac.real, jac.imag]), np.r_[error.real, error.imag], rcond=None)[0]
		num += step[:7]
		gains += step[7:]
	raise ValueError("Five-band factorization did not converge")


def quantize(num, den):
	weights = np.array([1, 2, 1])
	feedback = np.rint(den * 32768 / weights).astype(int)
	if max(abs(np.roots(feedback * weights))) >= 1:
		raise ValueError("Unstable quantized DSP section")
	expected = response(num) / response(den)
	best = np.inf
	for scale in range(int(np.ceil(num[0] * 8192 * 32768 / 32767)), int(num[0] * 8192) + 250):
		q = np.rint(num * 32768 * 8192 / scale / weights).astype(int)
		if max(abs(q)) > 32767:
			continue
		actual = response(q * weights) / response(feedback * weights) * scale / 8192
		error = max(abs(actual / expected - 1))
		if error < best:
			best = error
			section = [scale, q[1], feedback[1], q[2], feedback[2], q[0]]
			chosen = actual
	if not np.isfinite(best):
		raise ValueError("No representable scale")
	print(*section)
	return chosen


def cascade_numerator(delta):
	numerator = np.poly1d([1.])
	for den in poles:
		numerator *= np.poly1d(den)
	for i, gain in enumerate(delta):
		term = np.poly1d([1., 0., -1.]) * (gain * B[i])
		for j, den in enumerate(poles):
			if i != j:
				term *= np.poly1d(den)
		numerator += term
	return numerator


def check_profile_grid():
	pass_basis = [b * (1 - z**2) / response(d) for b, d in zip(B, poles)]
	counts = Counter()
	worst = 0
	levels = 10 ** (np.array([-12, -6, 0, 6, 12]) / 20)
	for gains in product(levels, repeat=5):
		delta = np.array(gains) - 1
		num = cascade_numerator(delta).c
		roots = np.roots(num)
		real = sorted(root.real for root in roots if root.imag == 0)
		counts[len(real)] += 1
		pairs = [(root, root.conjugate()) for root in roots if root.imag > 0]
		pairs.extend(zip(real[::2], real[1::2]))
		if len(pairs) != 5:
			raise ValueError("Incomplete factorization")
		pairs.sort(key=lambda pair: abs((1 - pair[0]) * (1 - pair[1])))
		actual = num[0]
		for (a, b), den in zip(pairs, poles):
			actual = actual * response([1, -(a+b).real, (a*b).real]) / response(den)
		target = 1 + sum(g * h for g, h in zip(delta, pass_basis))
		error = np.max(abs(actual - target))
		if not np.isfinite(error):
			raise ValueError("Invalid cascade response")
		worst = max(worst, error)
	print(f"Profiles by real zero count {dict(sorted(counts.items()))}")
	print(f"Maximum absolute complex error before quantization {worst:.6g}")


def cascade(profile):
	delta = np.array(profile) - 1
	numerator = cascade_numerator(delta)
	roots = sorted((r for r in numerator.r if r.imag > 0), key=abs, reverse=True)
	if len(roots) != 5:
		raise ValueError("Expected five conjugate pairs")
	target = 1 + delta @ [b * (1 - z**2) / response(d) for b, d in zip(B, poles)]
	actual = 1
	remainder = numerator[10]
	for i, (root, den) in enumerate(zip(roots, poles)):
		num = np.array([1., -2*root.real, abs(root)**2])
		a1 = round(den[1]*16384)
		a2 = round(den[2]*32768)
		if i < 2:
			gain = sum(den) / sum(num)

			def score(q):
				dc = sum(num) * q
				slope = q * (1 - num[2])
				quantized = round(num[1] * q / 2) * 2 + 2*q - round(dc)
				return abs(round(dc) / dc - 1) + abs(quantized / slope - 1) + (32760 - q) * 1e-8

			q0 = min(range(16000, 32760), key=score)
		elif i == 2:
			gain = remainder / (32760 / 32768)**2
			q0 = int(8192 * gain * 32768 / np.ceil(8192 * gain * 32768 / 32760))
		else:
			gain = 32760 / 32768
			q0 = 32760
		remainder /= gain
		scale = round(8192 * gain * 32768 / q0)
		q1 = round(num[1] * q0 / 2)
		q2 = round(sum(num) * q0) - 2*q1 - q0
		actual *= response([q0, 2*q1, q2]) / response([32768, 2*a1, a2]) * scale / 8192
		print(scale, q1, a1, q2, a2, q0)
	print(f"Five-section linear response error {max(abs(20*np.log10(abs(actual / target)))):.5f} dB")


A, B, C = np.array([[16320, 64, 0], [16137, 243, 4], [15410, 919, 55],
	[12625, 3031, 728], [4094, 5336, 6954]]).T / 16384
poles = np.column_stack([np.ones(5), -2*(A-C), (2*A-1)*(1-2*C) + 4*B*B])
z = np.exp(-2j * np.pi * np.geomspace(15, 23000, 1500) / 48000)
for profile in ([1.5, 0.75, 1.5, 0.75, 1.5], [0.75, 1.5, 0.75, 1.5, 0.75]):
	print("Band gains", *profile)
	gains, num, target, arm = fit(np.array(profile) - 1)
	words = np.rint(gains * 16384).astype(int)
	print("ARM pass and low gains", *words)
	actual = 1 + arm @ (words / 16384)
	pairs = sorted((r for r in np.roots(num) if r.imag > 0), key=abs, reverse=True)
	if len(pairs) != 3:
		raise ValueError("Expected three complex conjugate pairs for this profile")
	for root, den in zip(pairs, poles[2:]):
		section = np.array([1, -2*root.real, abs(root)**2]) * num[0]**(1/3)
		actual *= quantize(section, den)
		print(f"Stage peak gain {max(abs(actual)):.4f}")
	print(f"Maximum linear response error {max(abs(20*np.log10(abs(actual / target)))):.5f} dB")
	print("DSP cascade including implicit unity scales")
	cascade(profile)

check_profile_grid()
