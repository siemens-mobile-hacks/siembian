"""Reproduce the two offline five-band fits in .memory/dsp-equalizer.md with NumPy."""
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
