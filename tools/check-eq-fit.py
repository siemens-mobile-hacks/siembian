"""Check the diagnostic ARM/DSP split against the five parallel MDAIF bands."""
import itertools
from pathlib import Path
import subprocess

import numpy as np

from audio_build import audio_build_directory


source = Path(__file__).resolve().parents[1] / "baseport/drivers/isi"
profiles = list(itertools.product(range(2048, 6145, 1024), repeat=5))
with audio_build_directory() as directory:
	work = Path(directory)
	(work / "e32cmn.h").write_text("""
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstring>
using TUint8 = uint8_t;
using TUint16 = uint16_t;
using TUint32 = uint32_t;
using TBool = bool;
const bool ETrue = true, EFalse = false;
#define Min std::min
#define memclr(a,b) memset(a,0,b)
using TInt = int32_t;
using TInt16 = int16_t;
using TInt64 = int64_t;
#define Abs std::abs
#define Max std::max
const int KErrNone = 0, KErrArgument = -6, KErrNotSupported = -5, KMaxTInt = INT32_MAX;
""")
	(work / "grid.cpp").write_text("""
#include <cstdio>
#include "split_eq.h"

int main() {
	TSplitEq fit;
	TInt g[5];
	while (scanf("%d%d%d%d%d", g, g + 1, g + 2, g + 3, g + 4) == 5) {
		if (fit.Fit(g) != KErrNone)
			return 1;
		for (int value : fit.iPass)
			printf("%d ", value);
		for (int value : fit.iLow)
			printf("%d ", value);
		for (auto &section : fit.iWords) {
			for (int value : section)
				printf("%d ", value);
		}
		puts("");
	}
}
""")
	compiler = ["c++", "-std=c++11", "-O2", "-fsanitize=undefined", "-fno-sanitize-recover=all",
		"-I", work, "-I", source, source / "split_eq.cpp"]
	subprocess.run([*compiler, source / "equalizer.cpp",
		Path(__file__).with_name("check-eq-history.cpp"), "-o", work / "history"], check=True)
	subprocess.run([work / "history"], check=True)
	subprocess.run([*compiler, work / "grid.cpp", "-o", work / "grid"], check=True)
	data = "".join(" ".join(map(str, gains)) + "\n" for gains in profiles)
	result = subprocess.check_output([work / "grid"], input=data, text=True)
	coefficients = np.fromstring(result, dtype=int, sep=" ").reshape(len(profiles), 22)

a, b, c = np.array([[16320, 64, 0], [16137, 243, 4], [15410, 919, 55],
	[12625, 3031, 728], [4094, 5336, 6954]]).T[:, :, None] / 16384
# Bound each upper band's two state words over repeated 320-frame blocks.
for index in range(2, 5):
	x, y, z0 = a[index, 0], b[index, 0], c[index, 0]
	matrix = np.array([[2*x - 1, -2*y], [2*y, 1 - 2*z0]])
	drive = 12288 * np.array([2*y, 2*z0]) + 1
	power = np.eye(2)
	limit = np.zeros(2)
	for _ in range(320):
		limit += abs(power) @ drive
		power = power @ matrix
	tail = np.linalg.norm(power, ord=np.inf)
	if tail >= 1 or max(limit) / (1 - tail) >= 32767 or tail * 32768 > 0.001:
		raise ValueError(f"Band {index} has insufficient state margin or history")
	print(f"Band {index} state bound {max(limit)/(1 - tail):.2f}, prior state contribution {tail * 32768:.6f}")

z = np.exp(-2j * np.pi * np.geomspace(15, 23000, 1500) / 48000)
den = 1 - 2 * (a - c) * z + ((2*a - 1) * (1 - 2*c) + 4*b*b) * z*z
band = b * (1 - z*z) / den
low = z * (2*c * (1 - (2*a - 1)*z) + 4*b*b*z) / den
worst = 0
peak = 0
for gains, words in zip(profiles, coefficients):
	target = 1 + np.sum((np.array(gains)[:, None] / 4096 - 1) * band, axis=0)
	actual = 1 + np.sum((words[:2, None] * band[:2] + words[2:4, None] * low[:2]) / 16384, axis=0)
	peak = max(peak, np.max(abs(actual)))
	for scale, b1, a1, b2, a2, b0 in words[4:].reshape(3, 6):
		if max(abs(np.roots([32768, 2*a1, a2]))) >= 1:
			raise ValueError(f"Unstable feedback for {gains}")
		actual *= scale / 8192
		peak = max(peak, np.max(abs(actual)))
		actual *= (b0 + 2*b1*z + b2*z*z) / (32768 + 2*a1*z + a2*z*z)
		peak = max(peak, np.max(abs(actual)))
	error = np.max(abs(20 * np.log10(abs(actual / target))))
	if not np.isfinite(error) or error > 0.02 or peak >= 2:
		raise ValueError(f"{gains} gave {error:.5f} dB error and stage peak {peak:.4f}")
	worst = max(worst, error)
print(f"{len(profiles)} profiles, maximum error {worst:.5f} dB, maximum stage gain {peak:.4f}")
