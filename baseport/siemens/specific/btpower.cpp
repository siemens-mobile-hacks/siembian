#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <pasic.h>
#include <siemens_board.h>
#include <btpower.h>

const TInt KBluetoothSupply = 8;
const TInt KOutportPushPull = 2;
const TInt KBluetoothUart = 1;

class DBtPowerDevice : public DLogicalDevice {
public:
	TInt Install() {
		iVersion = TVersion(1, 0, 0);
		return SetName(&KBtPowerDevice);
	}

	void GetCaps(TDes8&) const {
	}

	TInt Create(DLogicalChannelBase*& aChannel);
};

class DBtPowerChannel : public DLogicalChannelBase {
public:
	~DBtPowerChannel();
	TInt DoCreate(TInt, const TDesC8*, const TVersion& aVersion);
	TInt Request(TInt aFunction, TAny*, TAny*);

private:
	TInt PowerOnInReset();
	TInt PowerOff();
	TBool iSupplyEnabled;
	RPmb8876Clock iClock;
	TUint32 iSavedClockPin;
};

TInt DBtPowerDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DBtPowerChannel;
	return aChannel ? KErrNone : KErrNoMemory;
}

TInt DBtPowerChannel::DoCreate(TInt, const TDesC8*, const TVersion& aVersion) {
	if (!Kern::CurrentThreadHasCapability(ECapabilityCommDD, __PLATSEC_DIAGNOSTIC_STRING("BtPower")))
		return KErrPermissionDenied;
	if (!Kern::QueryVersionSupported(iDevice->iVersion, aVersion))
		return KErrNotSupported;
	if (static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid != KHwidEl71)
		return KErrNotSupported;
	if (iDevice->iOpenChannels > 1)
		return KErrInUse;
	return KErrNone;
}

DBtPowerChannel::~DBtPowerChannel() {
	if (iSupplyEnabled)
		PowerOff();
}

TInt DBtPowerChannel::PowerOnInReset() {
	if (iSupplyEnabled)
		return KErrInUse;

	TInt r = Pasic::SetControlOutput(EPasicOutport, EFalse);
	if (r != KErrNone)
		return r;
	r = Pasic::SetOutportMode(KOutportPushPull);
	if (r != KErrNone)
		return r;

	iSavedClockPin = GPIO_PIN(GPIO_DSPIN0);
	iSupplyEnabled = ETrue;
	r = Pasic::SetVoltage(EPasicVrf3, KBluetoothSupply);
	if (r != KErrNone) {
		PowerOff();
		return r;
	}
	r = iClock.Open(EClk32K);
	if (r == KErrNone)
		r = iClock.Enable();
	if (r != KErrNone) {
		PowerOff();
		return r;
	}
	GPIO_PIN(GPIO_DSPIN0) = GPIO_OS_ALT1;
	return KErrNone;
}

TInt DBtPowerChannel::PowerOff() {
	TInt reset = Pasic::SetControlOutput(EPasicOutport, EFalse);
	TInt supply = Pasic::SetVoltage(EPasicVrf3, 0);
	GPIO_PIN(GPIO_DSPIN0) = iSavedClockPin;
	iClock.Close();
	iSupplyEnabled = supply != KErrNone;
	return reset != KErrNone ? reset : supply;
}

TInt DBtPowerChannel::Request(TInt aFunction, TAny*, TAny*) {
	switch (aFunction) {
		case EBtUartUnit:
			return KBluetoothUart;
		case EBtPowerOnInReset:
			return PowerOnInReset();
		case EBtReleaseReset:
			if (!iSupplyEnabled)
				return KErrNotReady;
			return Pasic::SetControlOutput(EPasicOutport, ETrue);
		case EBtPowerOff:
			return iSupplyEnabled ? PowerOff() : KErrNone;
		default:
			return KErrNotSupported;
	}
}

DECLARE_STANDARD_LDD() {
	return new DBtPowerDevice;
}
