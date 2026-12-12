#include <kernel/kernel.h>
#include <pmb8876_dsp.h>

_LIT(KName, "Hwa.Omap");

class DHwaPhysicalChannel : public DBase {
public:
	TPmb8876DspVersion iVersion;
};

class DHwaPhysicalDevice : public DPhysicalDevice {
public:
	DHwaPhysicalDevice() {
		iUnitsMask = 1;
		iVersion = TVersion(1, 1, 1071);
	}
	TInt Install() {
		return SetName(&KName);
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Validate(TInt aUnit, const TDesC8*, const TVersion& aVersion) {
		return aUnit == 0 && Kern::QueryVersionSupported(iVersion, aVersion) ? KErrNone : KErrNotSupported;
	}
	TInt Create(DBase*& aChannel, TInt, const TDesC8*, const TVersion&) {
		DHwaPhysicalChannel* channel = new DHwaPhysicalChannel;
		if (!channel)
			return KErrNoMemory;
		TInt r = Pmb8876Dsp::GetVersion(channel->iVersion);
		if (r != KErrNone) {
			delete channel;
			return r;
		}
		Kern::Printf("Hwa: Teak %04x/%04x", channel->iVersion.iMaskRom, channel->iVersion.iSubsystem);
		aChannel = channel;
		return KErrNone;
	}
};

DECLARE_STANDARD_PDD() {
	return new DHwaPhysicalDevice;
}
