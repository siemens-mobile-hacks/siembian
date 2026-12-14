#ifndef __SYSTEMPOWER_H__
#define __SYSTEMPOWER_H__

#include <e32cmn.h>

class SystemPower {
public:
	IMPORT_C static void SetPowerOffPending(TBool aPending);
};

#endif
