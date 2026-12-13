#ifndef __REALTIMECLOCK_H__
#define __REALTIMECLOCK_H__

#include <e32cmn.h>

class RealTimeClock {
public:
	IMPORT_C static TBool IsTimeSet();
};

#endif
