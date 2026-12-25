#ifndef __STOPWATCH_H__
#define __STOPWATCH_H__

#include <e32std.h>

// Counts GSM frames of 60 / 13 ms, the finest clock of user code.
class TStopwatch {
public:
	TStopwatch() : iStart(User::NTickCount()) {
	}
	TInt ElapsedUs() const {
		return TInt(TInt64(User::NTickCount() - iStart) * KFrameNumeratorUs / KFrameDenominator);
	}
	static const TInt KFrameNumeratorUs = 60000;
	static const TInt KFrameDenominator = 13;
private:
	TUint iStart;
};

#endif
