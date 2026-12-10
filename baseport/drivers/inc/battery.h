#ifndef __BATTERY_H__
#define __BATTERY_H__

#include <e32cmn.h>

struct TBatteryMeasurement {
	TInt iMilliVolts;
	TInt iDeciKelvin;
};

// The main battery as the board measures it, implemented by the board's vendor layer
class Battery {
public:
	IMPORT_C static TInt Measure(TBatteryMeasurement& aMeasurement);
};

#endif
