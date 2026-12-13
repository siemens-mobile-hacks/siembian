#ifndef SIMBA_BTPOWER_H
#define SIMBA_BTPOWER_H

#include <e32cmn.h>

_LIT(KBtPowerDevice, "BtPower");

enum TBtPowerControl {
	EBtUartUnit,
	EBtPowerOnInReset,
	EBtReleaseReset,
	EBtPowerOff
};

#ifndef __KERNEL_MODE__
class RBtPower : public RBusLogicalChannel {
public:
	TInt Open() {
		TInt r = User::LoadLogicalDevice(_L("btpower"));
		if (r != KErrNone && r != KErrAlreadyExists)
			return r;
		return DoCreate(KBtPowerDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
	}

	TInt UartUnitL() {
		TInt unit = DoControl(EBtUartUnit);
		User::LeaveIfError(unit);
		return unit;
	}

	void PowerOnInResetL() {
		User::LeaveIfError(DoControl(EBtPowerOnInReset));
	}

	void ReleaseResetL() {
		User::LeaveIfError(DoControl(EBtReleaseReset));
	}

	TInt PowerOff() {
		return DoControl(EBtPowerOff);
	}
};
#endif

#endif
