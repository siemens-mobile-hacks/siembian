#ifndef __SIEMENS_BATTERY_TABLES_H__
#define __SIEMENS_BATTERY_TABLES_H__

#include <e32def.h>

// A piecewise linear table of the firmware: y = y0 + shift(slope * (x - x0), shift) inside [x0, x1), y0 of the end
// segment outside the table, and the result shifted by iOutputShift. Shifts are sign-magnitude: left when positive.
struct TPwlSegment {
	TInt32 iX0;
	TInt32 iX1;
	TInt32 iY0;
	TInt32 iY1;
	TInt16 iSlope;
	TInt8 iShift;
};

struct TPwlTable {
	const TPwlSegment* iSegments;
	TInt iCount;
	TInt iOutputShift;
};

// A battery the firmware tells by its BSI resistor, with its depth of discharge in per mille over the voltage in mV
// when the radio does not transmit
struct TBatteryDef {
	TInt iId;
	TInt iResistor;
	TInt iDefinitionCapacityMah;
	const char* iVendor;
	const char* iName;
	TInt iModelCapacityMah;
	TPwlTable iCapacity;
};

// Per HWID: what the boot measurement adds to the voltage, and the limits and defaults of the reference voltages
struct TGaugeProfile {
	TInt iVoltageBootAdd;
	TInt iIdleVrefMin;
	TInt iIdleVrefMax;
	TInt iTxVrefMin;
	TInt iTxVrefMax;
	TInt iIdleVrefDefault;
	TInt iTxVrefDefault;
};

struct THwidGaugeProfile {
	TInt iHwid;
	TInt iProfile;
};

// The battery voltage filter of the firmware: one for the voltage measured while transmitting, one without
struct TVoltageFilterParams {
	TInt iInitOffset;
	TInt iMaxDown;
	TInt iMaxUp;
	TInt iKneeDown;
	TInt iKneeUp;
	TInt iPercentDown;
	TInt iPercentUp;
	TInt iPartnerDown;
	TInt iPartnerUp;
	TInt iMarginDown;
	TInt iMarginUp;
	TInt iChargingDown;
	TInt iChargingUp;
};

enum TVoltageFilter {
	EVoltageFilterTx,
	EVoltageFilterIdle,
	EVoltageFilterCount
};

extern const TPwlTable KCapacityRemap;
extern const TBatteryDef KBatteryDefs[];
extern const TInt KBatteryDefCount;
extern const TGaugeProfile KGaugeProfiles[];
extern const THwidGaugeProfile KHwidGaugeProfiles[];
extern const TInt KHwidGaugeProfileCount;
extern const TInt KDefaultGaugeProfile;
extern const TVoltageFilterParams KVoltageFilters[EVoltageFilterCount];

#endif
