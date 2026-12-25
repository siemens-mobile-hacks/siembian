#ifndef __D_RTC_H__
#define __D_RTC_H__

#include <e32cmn.h>

_LIT(KRtcTestDevice, "RtcTest");

enum TRtcTestControl {
	ERtcTestSeconds
};

#ifndef __KERNEL_MODE__
#include <e32std.h>

// The seconds from 2000 in the clock that runs while the phone is off.
class RRtcTest : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(KRtcTestDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
	}
	TInt Seconds(TInt& aSeconds) {
		return DoControl(ERtcTestSeconds, &aSeconds);
	}
};
#endif

#endif
