#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>

// The PMIC switches the phone off unless its watchdog input sees an edge at least every few seconds, and no
// sooner than 450 ms after the previous one; the EL71 firmware toggles it from the frame interrupt every 2.2 s,
// so the edges keep coming while the kernel is still starting
const TInt KPmWadogPinGpio = GPIO_DSPOUT1;
const TInt KPmWadogPeriodMs = 2200;

NONSHARABLE_CLASS(El71) : public Pmb8876Assp {
public:
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
protected:
	virtual void MsTick();
private:
	TInt iWatchdogTicks;
};

GLDEF_D El71 TheVariant;

EXPORT_C Asic* VariantInitialise() {
	return &TheVariant;
}

void El71::MsTick() {
	if (--iWatchdogTicks > 0)
		return;
	iWatchdogTicks = KPmWadogPeriodMs * 1000 / MsTickPeriod();
	GPIO_PIN(KPmWadogPinGpio) ^= GPIO_DATA;
}

TInt El71::VariantHal(TInt /*aFunction*/, TAny* /*a1*/, TAny* /*a2*/) {
	return KErrNotSupported;
}

TPtr8 El71::MachineConfiguration() {
	return TPtr8((TUint8*)&Kern::MachineConfig(), sizeof(TMachineConfig), sizeof(TMachineConfig));
}
