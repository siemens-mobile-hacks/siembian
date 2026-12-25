#include "colorbars.h"

const TInt KBars = 8;
const TInt KBarLumaStep = 8;
const TInt KLineTolerance = 8;

struct TBar {
	TInt iY;
	TInt iU;
	TInt iV;
};

static TBool IsComplete(const TDesC8& aFrame, const TSize& aSize) {
	return aFrame.Length() == aSize.iWidth * aSize.iHeight * 3 / 2;
}

static TBar ReadBar(const TDesC8& aFrame, const TSize& aSize, TInt aBar, TInt aLine) {
	TInt x = (2 * aBar + 1) * aSize.iWidth / (2 * KBars);
	TInt lumaBytes = aSize.iWidth * aSize.iHeight;
	TInt chroma = lumaBytes + aLine / 2 * (aSize.iWidth / 2) + x / 2;
	TBar bar = { aFrame[aLine * aSize.iWidth + x], aFrame[chroma], aFrame[chroma + lumaBytes / 4] };
	return bar;
}

// In every set of colour bars cyan has the largest U - V, red the largest V - U, and cyan is the brighter one.
TBool ColorBars::AreShown(const TDesC8& aFrame, const TSize& aSize) {
	if (!IsComplete(aFrame, aSize))
		return EFalse;
	TBar bars[KBars];
	TInt cyan = 0;
	TInt red = 0;
	for (TInt i = 0; i < KBars; ++i) {
		bars[i] = ReadBar(aFrame, aSize, i, aSize.iHeight / 2);
		if (i && Abs(bars[i].iY - bars[i - 1].iY) < KBarLumaStep)
			return EFalse;
		if (bars[i].iU - bars[i].iV > bars[cyan].iU - bars[cyan].iV)
			cyan = i;
		if (bars[i].iV - bars[i].iU > bars[red].iV - bars[red].iU)
			red = i;
	}
	return bars[cyan].iY > bars[red].iY + KBarLumaStep;
}

TInt ColorBars::CountShifted(const TDesC8& aFrame, const TSize& aSize) {
	if (!IsComplete(aFrame, aSize))
		return KBars;
	TInt shifted = 0;
	for (TInt i = 0; i < KBars; ++i) {
		TBar first = ReadBar(aFrame, aSize, i, 2);
		TBar last = ReadBar(aFrame, aSize, i, aSize.iHeight - 2);
		if (Abs(first.iY - last.iY) > KLineTolerance || Abs(first.iU - last.iU) > KLineTolerance ||
				Abs(first.iV - last.iV) > KLineTolerance)
			++shifted;
	}
	return shifted;
}
