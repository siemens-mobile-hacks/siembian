#include <e32std.h>
#include "d_clock.h"
#include "tap.h"

// The camera is the only user of CLKOUT2 and is off during the tests.
const TUint KRate12M = 12000000;
const TUint KRate24M = 24000000;
const TUint KRate48M = 48000000;
const TUint KUnsupportedRate = 13000000;

static TClockNodeInfo Node(RClockTest& aClock, TClockNode aId) {
	TClockNodeInfo node;
	Mem::FillZ(&node, sizeof(node));
	TInt r = aClock.Node(aId, node);
	if (r != KErrNone)
		Tap::Equal(r, KErrNone, "read the clock tree");
	return node;
}

static TInt EnableExact(RClockTest& aClock, TUint aHz) {
	return aClock.Enable(aHz, aHz, aHz);
}

static TUint Rate(RClockTest& aClock) {
	TUint hz = 0;
	TInt r = aClock.Rate(hz);
	return r == KErrNone ? hz : r;
}

static void TestSingleOwner(RClockTest& aFirst) {
	TUint hz;
	Tap::Equal(aFirst.Rate(hz), KErrNotReady, "a clock that is off has no rate");
	Tap::Equal(EnableExact(aFirst, KUnsupportedRate), KErrNotSupported, "a rate the divider cannot make is rejected");
	Tap::Equal(Node(aFirst, EClockOut2).iUsers, 0, "a rejected request leaves no user");

	TClockNodeInfo source = Node(aFirst, EClockPhase4);
	TClockNodeInfo bus = Node(aFirst, EClockAhbPer);
	Tap::Equal(EnableExact(aFirst, KRate24M), KErrNone, "enable the clock");
	Tap::Equal(Node(aFirst, EClockOut2).iEffectiveHz, KRate24M, "the output runs at the requested rate");
	Tap::Equal(aFirst.SetRate(KRate48M), KErrNone, "the only owner changes the rate");
	Tap::Equal(Node(aFirst, EClockOut2).iEffectiveHz, KRate48M, "the output follows the new rate");
	TClockNodeInfo busWhileOn = Node(aFirst, EClockAhbPer);
	Tap::Equal(busWhileOn.iDivisor, bus.iDivisor, "the peripheral bus keeps its divider");
	Tap::Equal(busWhileOn.iParent, bus.iParent, "the peripheral bus keeps its source");
	aFirst.Disable();
	Tap::Equal(Node(aFirst, EClockOut2).iEffectiveHz, 0, "the last owner stops the output");
	Tap::Equal(Node(aFirst, EClockPhase4).iEffectiveHz, source.iEffectiveHz, "its source returns to the first state");
}

static void TestSharedOwners(RClockTest& aFirst, RClockTest& aSecond) {
	Tap::Equal(EnableExact(aFirst, KRate24M), KErrNone, "the first owner enables the clock");
	Tap::Equal(EnableExact(aSecond, KRate48M), KErrInUse, "the second owner cannot change a rate in use");
	Tap::Equal(Node(aFirst, EClockOut2).iUsers, 1, "the refused owner is not counted");
	Tap::Equal(aSecond.Enable(KRate12M, KRate12M, KRate48M), KErrNone, "the second owner accepts the rate in use");
	Tap::Equal(Rate(aSecond), KRate24M, "both owners get the same rate");
	Tap::Equal(aFirst.SetRate(KRate48M), KErrInUse, "a shared rate cannot be changed");
	aFirst.Disable();
	aFirst.Disable();
	Tap::Equal(Node(aFirst, EClockOut2).iEffectiveHz, KRate24M, "the clock runs until the last owner leaves");
	Tap::Equal(aSecond.Enable(KRate12M, KRate12M, KRate48M), KErrNone, "the last owner repeats its request");
	Tap::Equal(Rate(aSecond), KRate24M, "the repeated request keeps the rate");
	aSecond.Disable();
	Tap::Equal(Node(aFirst, EClockOut2).iEffectiveHz, 0, "the clock stops after the last owner");
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadLogicalDevice(_L("d_clock"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the test driver");
	RClockTest first;
	RClockTest second;
	Tap::Equal(first.Open(EClkCount), KErrArgument, "an unknown clock is rejected");
	r = first.Open(EClkOut2);
	if (r == KErrNone)
		r = second.Open(EClkOut2);
	Tap::Equal(r, KErrNone, "open the clock twice");
	if (r != KErrNone)
		return Tap::Finish();

	TestSingleOwner(first);
	TestSharedOwners(first, second);
	second.Close();
	first.Close();
	User::FreeLogicalDevice(KClockTestDevice);
	return Tap::Finish();
}
