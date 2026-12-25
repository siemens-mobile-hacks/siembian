#ifndef __D_CLOCK_H__
#define __D_CLOCK_H__

#include <e32cmn.h>
#include <pmb8876_clock_client.h>

_LIT(KClockTestDevice, "ClockTest");

enum TClockTestControl {
	EClockTestOpen,
	EClockTestEnable,
	EClockTestSetRate,
	EClockTestRate,
	EClockTestDisable,
	EClockTestNode
};

struct TClockTestRange {
	TUint iMin;
	TUint iPreferred;
	TUint iMax;
};

#ifndef __KERNEL_MODE__
#include <e32std.h>

// One channel is one driver that owns one clock.
class RClockTest : public RBusLogicalChannel {
public:
	TInt Open(TPmb8876ClockId aId) {
		TInt r = DoCreate(KClockTestDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
		if (r != KErrNone)
			return r;
		r = DoControl(EClockTestOpen, reinterpret_cast<TAny*>(aId));
		if (r != KErrNone)
			Close();
		return r;
	}
	TInt Enable(TUint aMin, TUint aPreferred, TUint aMax) {
		TClockTestRange range = { aMin, aPreferred, aMax };
		return DoControl(EClockTestEnable, &range);
	}
	TInt SetRate(TUint aHz) {
		TClockTestRange range = { aHz, aHz, aHz };
		return DoControl(EClockTestSetRate, &range);
	}
	TInt Rate(TUint& aHz) {
		return DoControl(EClockTestRate, &aHz);
	}
	void Disable() {
		DoControl(EClockTestDisable);
	}
	TInt Node(TClockNode aId, TClockNodeInfo& aNode) {
		return DoControl(EClockTestNode, reinterpret_cast<TAny*>(aId), &aNode);
	}
};
#endif

#endif
