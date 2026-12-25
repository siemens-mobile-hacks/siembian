#include <kernel/kern_priv.h>
#include <pmb8876_assp.h>
#include "d_clock.h"

class DClockTestDevice : public DLogicalDevice {
public:
	TInt Install() {
		iVersion = TVersion(1, 0, 0);
		return SetName(&KClockTestDevice);
	}
	void GetCaps(TDes8&) const {
	}
	TInt Create(DLogicalChannelBase*& aChannel);
};

class DClockTestChannel : public DLogicalChannelBase {
public:
	~DClockTestChannel() {
		iClock.Close();
	}
	TInt DoCreate(TInt, const TDesC8*, const TVersion&) {
		return KErrNone;
	}
	TInt Request(TInt aFunction, TAny* a1, TAny* a2);
private:
	RPmb8876Clock iClock;
};

TInt DClockTestDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DClockTestChannel;
	return aChannel ? KErrNone : KErrNoMemory;
}

static TClockRate ReadRate(const TAny* aRange) {
	TClockTestRange range;
	kumemget32(&range, aRange, sizeof(range));
	return TClockRate::Range(range.iMin, range.iPreferred, range.iMax);
}

static TInt WriteNode(TUint aId, TAny* aNode) {
	if (aId >= EClockNodeCount)
		return KErrArgument;
	TClockNodeInfo nodes[EClockNodeCount];
	TInt count = EClockNodeCount;
	TInt r = Pmb8876Assp::ClockSnapshot(nodes, count);
	if (r == KErrNone)
		kumemput32(aNode, &nodes[aId], sizeof(nodes[aId]));
	return r;
}

TInt DClockTestChannel::Request(TInt aFunction, TAny* a1, TAny* a2) {
	switch (aFunction) {
		case EClockTestOpen:
			return iClock.Open(static_cast<TPmb8876ClockId>(reinterpret_cast<TInt>(a1)));
		case EClockTestEnable:
			return iClock.Enable(ReadRate(a1));
		case EClockTestSetRate:
			return iClock.SetRate(ReadRate(a1));
		case EClockTestRate: {
			TUint hz;
			TInt r = iClock.Rate(hz);
			if (r == KErrNone)
				kumemput32(a1, &hz, sizeof(hz));
			return r;
		}
		case EClockTestDisable:
			iClock.Disable();
			return KErrNone;
		case EClockTestNode:
			return WriteNode(reinterpret_cast<TUint>(a1), a2);
		default:
			return KErrNotSupported;
	}
}

DECLARE_STANDARD_LDD() {
	return new DClockTestDevice;
}
