#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include "d_rtc.h"

class DRtcTestDevice : public DLogicalDevice {
public:
	TInt Install() {
		iVersion = TVersion(1, 0, 0);
		return SetName(&KRtcTestDevice);
	}
	void GetCaps(TDes8&) const {
	}
	TInt Create(DLogicalChannelBase*& aChannel);
};

class DRtcTestChannel : public DLogicalChannelBase {
public:
	TInt DoCreate(TInt, const TDesC8*, const TVersion&) {
		return KErrNone;
	}
	TInt Request(TInt aFunction, TAny* a1, TAny*);
};

TInt DRtcTestDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DRtcTestChannel;
	return aChannel ? KErrNone : KErrNoMemory;
}

TInt DRtcTestChannel::Request(TInt aFunction, TAny* a1, TAny*) {
	if (aFunction != ERtcTestSeconds)
		return KErrNotSupported;
	TInt seconds;
	TInt r = Arch::TheAsic()->SystemTimeInSecondsFrom2000(seconds);
	if (r == KErrNone)
		kumemput32(a1, &seconds, sizeof(seconds));
	return r;
}

DECLARE_STANDARD_LDD() {
	return new DRtcTestDevice;
}
