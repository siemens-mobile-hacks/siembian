#ifndef __PMIC_H__
#define __PMIC_H__

#include <e32def.h>

// Board power management chip, implemented by the driver of the chip the board carries
class Pmic {
public:
	enum TLight {
		EDisplayLight,
		EKeypadLight
	};
public:
	IMPORT_C static TInt SetLight(TLight aLight, TInt aPercent);
	IMPORT_C static TInt SetVibra(TInt aPercent);
	IMPORT_C static void PowerOff();
};

#endif
