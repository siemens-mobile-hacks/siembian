#include "colorbars.h"

const TInt KBarLumaStep = 8;
const TInt KBarTolerance = 8;
const TInt KNeutralChroma = 128;
const TInt KGrayTolerance = 16;
const TInt KCheckedLines = 4;

struct TColor {
	TInt iY;
	TInt iU;
	TInt iV;
};

struct TPattern {
	TInt iBars;
	TInt iBlue;
	TInt iRed;
	TInt iGray;
};

static const TPattern KPatterns[] = {
	{ 8, 1, 2, 0 }, // OV9650
	{ 5, 0, 2, 3 }  // MT9M111, brighter towards the bottom
};
const TInt KPatternCount = sizeof(KPatterns) / sizeof(KPatterns[0]);

static TColor ReadPixel(const TDesC8& aFrame, const TSize& aSize, TInt aX, TInt aLine) {
	TInt lumaBytes = aSize.iWidth * aSize.iHeight;
	TInt chroma = lumaBytes + aLine / 2 * (aSize.iWidth / 2) + aX / 2;
	TColor color = { aFrame[aLine * aSize.iWidth + aX], aFrame[chroma], aFrame[chroma + lumaBytes / 4] };
	return color;
}

static TBool IsNear(TInt aFirst, TInt aSecond) {
	return Abs(aFirst - aSecond) <= KBarTolerance;
}

static TBool IsGray(const TColor& aColor) {
	return Abs(aColor.iU - KNeutralChroma) <= KGrayTolerance && Abs(aColor.iV - KNeutralChroma) <= KGrayTolerance;
}

static TBool HasPattern(const TDesC8& aFrame, const TSize& aSize, const TPattern& aPattern, TInt aLine) {
	TInt lastY = 0;
	for (TInt i = 0; i < aPattern.iBars; ++i) {
		TColor left = ReadPixel(aFrame, aSize, (8 * i + 3) * aSize.iWidth / (8 * aPattern.iBars), aLine);
		TColor right = ReadPixel(aFrame, aSize, (8 * i + 5) * aSize.iWidth / (8 * aPattern.iBars), aLine);
		if (!IsNear(left.iY, right.iY) || !IsNear(left.iU, right.iU) || !IsNear(left.iV, right.iV))
			return EFalse;
		if (i && Abs(left.iY - lastY) < KBarLumaStep)
			return EFalse;
		if ((i == aPattern.iBlue && left.iU <= left.iV) || (i == aPattern.iRed && left.iV <= left.iU))
			return EFalse;
		if (i == aPattern.iGray && !IsGray(left))
			return EFalse;
		lastY = left.iY;
	}
	return ETrue;
}

static TInt CountLines(const TDesC8& aFrame, const TSize& aSize, const TPattern& aPattern) {
	TInt lines = 0;
	for (TInt i = 1; i <= KCheckedLines; ++i)
		lines += HasPattern(aFrame, aSize, aPattern, aSize.iHeight * i / KCheckedLines - 2);
	return lines;
}

TBool ColorBars::AreShown(const TDesC8& aFrame, const TSize& aSize) {
	if (aFrame.Length() != aSize.iWidth * aSize.iHeight * 3 / 2)
		return EFalse;
	for (TInt i = 0; i < KPatternCount; ++i) {
		if (CountLines(aFrame, aSize, KPatterns[i]) == KCheckedLines)
			return ETrue;
	}
	return EFalse;
}
