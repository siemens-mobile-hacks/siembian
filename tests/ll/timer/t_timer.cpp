#include <e32std.h>
#include "tap.h"

// The nanokernel tick is the GSM frame of 60 / 13 ms. User code cannot read a finer clock.
const TInt KFrameNumeratorUs = 60000;
const TInt KFrameDenominator = 13;
const TInt KTickUs = 15625;
const TInt KTickCountReads = 130;
const TInt KMaxLatenessUs = 2 * KTickUs;
const TInt KHostIntervalMs = 5000;

static const TInt KDelaysUs[] = { 1, 11010, 20000, 50000 };

typedef void (RTimer::*TRequest)(TRequestStatus& aStatus, TTimeIntervalMicroSeconds32 aInterval);

static TInt FramesToUs(TInt aFrames) {
	return aFrames * KFrameNumeratorUs / KFrameDenominator;
}

static TInt MeasureFrames(RTimer& aTimer, TRequest aRequest, TInt aDelayUs) {
	TRequestStatus status;
	TUint start = User::NTickCount();
	(aTimer.*aRequest)(status, aDelayUs);
	User::WaitForRequest(status);
	return User::NTickCount() - start;
}

// The pause shifts the requests over the frames of a system tick. A request can come at the end of its frame, so
// only the frames after it surely belong to the measured time.
static void TestDelays(RTimer& aTimer, TRequest aRequest, const char* aNotEarly, const char* aNotLate) {
	TInt early = 0;
	TInt late = 0;
	for (TUint i = 0; i < sizeof(KDelaysUs) / sizeof(KDelaysUs[0]); ++i) {
		TInt shortest = KMaxTInt;
		TInt longest = 0;
		for (TInt request = 0; request < KFrameDenominator; ++request) {
			MeasureFrames(aTimer, &RTimer::HighRes, FramesToUs(request));
			TInt frames = MeasureFrames(aTimer, aRequest, KDelaysUs[i]);
			shortest = Min(shortest, frames);
			longest = Max(longest, frames);
		}
		TBool isEarly = FramesToUs(shortest - 1) < KDelaysUs[i];
		TBool isLate = FramesToUs(longest) > KDelaysUs[i] + KMaxLatenessUs;
		if (isEarly || isLate)
			Tap::Print("    # %d us took %d to %d frames\n", KDelaysUs[i], shortest, longest);
		early += isEarly;
		late += isLate;
	}
	Tap::Equal(early, 0, aNotEarly);
	Tap::Equal(late, 0, aNotLate);
}

// Lock moves the origin of the kernel's tick queue. HighRes leaves the queue alone, so the origin ages meanwhile.
static void TestTickCount(RTimer& aTimer) {
	TInt backwards = 0;
	for (TInt i = 0; i < KTickCountReads; ++i) {
		MeasureFrames(aTimer, &RTimer::HighRes, FramesToUs(i % KFrameDenominator));
		TRequestStatus status;
		TUint before = User::TickCount();
		aTimer.Lock(status, ETwelveOClock);
		TUint after = User::TickCount();
		aTimer.Cancel();
		User::WaitForRequest(status);
		if (TInt(after - before) < 0)
			++backwards;
	}
	Tap::Equal(backwards, 0, "the tick count never goes back");
}

GLDEF_C TInt E32Main() {
	RTimer timer;
	TInt r = timer.CreateLocal();
	Tap::Equal(r, KErrNone, "create the timer");
	if (r != KErrNone)
		return Tap::Finish();
	RThread().SetPriority(EPriorityRealTime);

	TestDelays(timer, &RTimer::After, "After is never early", "After is late by two ticks at most");
	TestDelays(timer, &RTimer::HighRes, "HighRes is never early", "HighRes is late by two ticks at most");
	TestTickCount(timer);

	Tap::Print("# HOST-CMD: INTERVAL_START\n");
	User::After(KHostIntervalMs * 1000);
	Tap::Print("# HOST-CMD: INTERVAL_END %d\n", KHostIntervalMs);
	timer.Close();
	return Tap::Finish();
}
