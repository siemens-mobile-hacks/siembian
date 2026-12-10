#ifndef __BATTERY_H__
#define __BATTERY_H__

#include <e32cmn.h>

class TDfc;

struct TBatteryInfo {
	TInt iMilliVolts;
	TInt iDeciKelvin;
	TInt iCapacity;
	TBool iLow;
};

// The main battery as the board measures and gauges it, implemented by the board's vendor layer. iCapacity is in
// percent; iLow is set when the battery must be charged soon.
class Battery {
public:
	IMPORT_C static void GetState(TBatteryInfo& aState);
	// aDfc is queued after every measurement that changes the capacity or iLow
	IMPORT_C static void NotifyChange(TDfc* aDfc);
};

#endif
