#include "split_eq.h"

namespace {
const TInt KOne = 1 << 24;

struct TComplex {
	TInt iReal;
	TInt iImag;
};

struct TBand {
	TInt iB;
	TComplex iPole;
	TInt iRadiusSquared;
	TInt iPassImag;
};

// Q24 poles and normalized pass residues from the MDAIF state equations.
const TBand KBands[] = {
	{   65536, { 16711680,  113512 }, 16647168,  9724167 },
	{  248832, { 16520192,  430990 }, 16278177, 10144077 },
	{  941056, { 15723520, 1629957 }, 14894357, 11320133 },
	{ 3103744, { 12182528, 5375842 }, 10568718, 15063748 },
	{ 5464064, { -2928640, 9464036 },  5849893, 19149653 }
};
const TComplex KLow[] = { { 0, -19372660 }, { 276168, -19532106 } };

TInt Multiply(TInt a, TInt b) {
	return (TInt64(a) * b + KOne / 2) >> 24;
}

TComplex Product(TComplex a, TComplex b) {
	TComplex result = {
		Multiply(a.iReal, b.iReal) - Multiply(a.iImag, b.iImag),
		Multiply(a.iReal, b.iImag) + Multiply(a.iImag, b.iReal)
	};
	return result;
}

TComplex Divide(TComplex a, TComplex b) {
	TInt norm = Multiply(b.iReal, b.iReal) + Multiply(b.iImag, b.iImag);
	TComplex result = {
		TInt((TInt64(a.iReal) * b.iReal + TInt64(a.iImag) * b.iImag) / norm),
		TInt((TInt64(a.iImag) * b.iReal - TInt64(a.iReal) * b.iImag) / norm)
	};
	return result;
}

TComplex Evaluate(TComplex aPole, const TBand& aBand, TComplex aResidue) {
	TComplex delta = { aPole.iReal - aBand.iPole.iReal, aPole.iImag - aBand.iPole.iImag };
	TComplex first = Divide(aResidue, delta);
	delta.iImag = aPole.iImag + aBand.iPole.iImag;
	aResidue.iImag = -aResidue.iImag;
	TComplex second = Divide(aResidue, delta);
	TComplex result = {
		Multiply(aBand.iB, first.iReal + second.iReal),
		Multiply(aBand.iB, first.iImag + second.iImag)
	};
	return result;
}

TInt Quantize(const TBand& aBand, TComplex aResidue, TInt aGain, TInt16* aWords) {
	TInt a1 = -aBand.iPole.iReal;
	TInt a2 = aBand.iRadiusSquared;
	TInt b1 = Multiply(aGain, a1 + Multiply(aBand.iB, aResidue.iReal));
	TInt dot = Multiply(aResidue.iReal, aBand.iPole.iReal) + Multiply(aResidue.iImag, aBand.iPole.iImag);
	TInt b2 = Multiply(aGain, a2 - 2 * Multiply(aBand.iB, dot));
	TInt feedback = (a2 + 256) >> 9;
	TInt dc = KOne + 2 * a1 + a2;
	TInt quantizedDc = KOne + 2 * a1 + feedback * 512;
	if (feedback >= 32768 || quantizedDc <= 0 || KOne - 2 * a1 + feedback * 512 <= 0)
		return KErrArgument;
	TInt target = TInt64(aGain + 2 * b1 + b2) * quantizedDc / dc;
	// Convert Q24 numerator terms to Q13 scale times Q15 coefficient.
	aGain *= 16;
	b1 *= 16;
	b2 *= 16;
	target *= 16;
	TInt best = KMaxTInt;
	TInt start = (aGain + 32766) / 32767;
	for (TInt scale = start; scale < start + 192; ++scale) {
		TInt q0 = (aGain + scale / 2) / scale;
		TInt q1 = (b1 + (b1 < 0 ? -scale : scale) / 2) / scale;
		TInt q2 = (b2 + (b2 < 0 ? -scale : scale) / 2) / scale;
		if (q0 > 32767 || Abs(q1) > 32767 || Abs(q2) > 32767)
			continue;
		TInt error = Abs((q0 + 2 * q1 + q2) * scale - target) * 32 +
			Abs(q0 * scale - aGain) + Abs(q1 * scale - b1) + Abs(q2 * scale - b2);
		if (error < best) {
			best = error;
			aWords[0] = scale;
			aWords[1] = q1;
			aWords[2] = a1 / 512;
			aWords[3] = q2;
			aWords[4] = feedback;
			aWords[5] = q0;
		}
	}
	return best == KMaxTInt ? KErrNotSupported : KErrNone;
}
}

TInt TSplitEq::Fit(const TInt (&aGainQ12)[5]) {
	TInt gain = KOne;
	for (TInt i = 0; i < 5; ++i) {
		if (aGainQ12[i] < 2048 || aGainQ12[i] > 6144)
			return KErrNotSupported;
		gain += (TInt64(aGainQ12[i] - 4096) * KBands[i].iB) >> 12;
	}
	TComplex target[5];
	TComplex residue[5];
	for (TInt i = 0; i < 5; ++i) {
		TInt amount = TInt64(aGainQ12[i] - 4096) * 4096 * KOne / gain;
		target[i].iReal = Multiply(amount, KBands[i].iPole.iReal);
		target[i].iImag = Multiply(amount, KBands[i].iPassImag);
		residue[i] = target[i];
	}
	// Match each pole residue after accounting for the other cascade stages.
	for (TInt iteration = 0; iteration < 24; ++iteration) {
		TInt change = 0;
		for (TInt i = 0; i < 5; ++i) {
			TComplex other = { KOne, 0 };
			for (TInt j = 0; j < 5; ++j) {
				if (i == j || (i < 2 && j < 2))
					continue;
				TComplex value = Evaluate(KBands[i].iPole, KBands[j], residue[j]);
				if (j < 2) {
					other.iReal += value.iReal;
					other.iImag += value.iImag;
				} else {
					value.iReal += KOne;
					other = Product(other, value);
				}
			}
			if (Abs(other.iReal) + Abs(other.iImag) < KOne / 4)
				return KErrNotSupported;
			TComplex next = Divide(target[i], other);
			if (Abs(next.iReal) > 2 * KOne || Abs(next.iImag) > 2 * KOne)
				return KErrNotSupported;
			change = Max(change, Abs(next.iReal - residue[i].iReal));
			change = Max(change, Abs(next.iImag - residue[i].iImag));
			residue[i] = next;
		}
		if (change <= 16)
			break;
		if (iteration == 23)
			return KErrNotSupported;
	}
	TInt direct = KOne;
	for (TInt i = 0; i < 2; ++i) {
		TInt real = KBands[i].iPole.iReal;
		TInt imag = KBands[i].iPassImag;
		TInt determinant = Multiply(real, KLow[i].iImag) - Multiply(imag, KLow[i].iReal);
		iPass[i] = (TInt64(residue[i].iReal) * KLow[i].iImag - TInt64(residue[i].iImag) * KLow[i].iReal) / determinant;
		iLow[i] = (TInt64(residue[i].iImag) * real - TInt64(residue[i].iReal) * imag) / determinant;
		direct -= Multiply(KBands[i].iB, iPass[i]);
	}
	for (TInt i = 0; i < 2; ++i) {
		iPass[i] = ((TInt64(iPass[i]) * KOne / direct) + 512) >> 10;
		iLow[i] = ((TInt64(iLow[i]) * KOne / direct) + 512) >> 10;
	}
	for (TInt i = 0; i < 3; ++i) {
		TInt r = Quantize(KBands[i + 2], residue[i + 2], i == 2 ? Multiply(gain, direct) : KOne, iWords[i]);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

TBool TSplitEq::Invert(TUint16* aBuffer, TInt aWords) const {
	// Solve the three sections backwards and carry the rounded DSP state forward.
	for (TInt section = 2; section >= 0; --section) {
		const TInt16* c = iWords[section];
		TInt inverseB0 = ((1 << 30) + c[5] / 2) / c[5];
		TInt inverseScale = ((1 << 28) + c[0] / 2) / c[0];
		for (TInt channel = 0; channel < 2; ++channel) {
			TInt u1 = 0;
			TInt u2 = 0;
			TInt y1 = 0;
			TInt y2 = 0;
			for (TInt i = channel; i < aWords; i += 2) {
				TInt y = TInt16(aBuffer[i]);
				if (section == 2)
					y >>= 1;
				TInt64 feedback = 2 * TInt64(c[2]) * y1 + TInt64(c[4]) * y2;
				TInt64 feedforward = 2 * TInt64(c[1]) * u1 + TInt64(c[3]) * u2;
				TInt64 residual = TInt64(32768) * y + feedback - feedforward;
				TInt u = (residual * inverseB0 + (1 << 29)) >> 30;
				if (u < -32768 || u > 32767)
					return EFalse;
				TInt input = (TInt64(u) * inverseScale + 16384) >> 15;
				if (input < -32768 || input > 32767)
					return EFalse;
				aBuffer[i] = input;
				u2 = u1;
				u1 = (input * c[0] + 4096) >> 13;
				y2 = y1;
				y1 = (c[5] * TInt64(u1) + feedforward - feedback + 16384) >> 15;
				if (y1 < -32768 || y1 > 32767)
					return EFalse;
			}
		}
	}
	return ETrue;
}
