#ifndef __ACCESSORY_H__
#define __ACCESSORY_H__

#include <e32cmn.h>

class TDfc;

enum TWiredAccessory {
	EWiredNone,
	EWiredMono,
	EWiredStereo,
	EWiredMusic,
	EWiredSerial,
	EWiredUsb,
	EWiredUsbPowered,
	EWiredTty,
	EWiredOther
};

struct TPhyWasState {
	TWiredAccessory iAccessory;
	TBool iButtonDown;
};

struct TPhyWasEvent : public TPhyWasState {
	TBool iChargerPresent;
};

class PhyWas {
public:
	IMPORT_C static TPhyWasState State();
	IMPORT_C static TInt NextChange(TDfc& aDfc, TPhyWasEvent& aState);
	IMPORT_C static TInt Subscribe(TDfc& aDfc);
	IMPORT_C static void Unsubscribe(TDfc& aDfc);
};

#endif
