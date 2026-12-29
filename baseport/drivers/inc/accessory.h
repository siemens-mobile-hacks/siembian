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

struct TAccessoryPortState {
	TWiredAccessory iAccessory;
	TBool iButtonDown;
	TBool iChargerPresent;
};

class AccessoryPort {
public:
	IMPORT_C static TAccessoryPortState State();
	IMPORT_C static TInt NextChange(TDfc& aDfc, TAccessoryPortState& aState);
	IMPORT_C static TInt Subscribe(TDfc& aDfc);
	IMPORT_C static void Unsubscribe(TDfc& aDfc);
};

#endif
