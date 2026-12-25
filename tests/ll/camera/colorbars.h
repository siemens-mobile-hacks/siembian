#ifndef __COLORBARS_H__
#define __COLORBARS_H__

#include <e32std.h>

// The test picture of the sensor in a frame of three planes: Y, U and V.
class ColorBars {
public:
	static TBool AreShown(const TDesC8& aFrame, const TSize& aSize);
	static TInt CountShifted(const TDesC8& aFrame, const TSize& aSize);
};

#endif
