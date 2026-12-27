#ifndef __PMB8876_MCI_H__
#define __PMB8876_MCI_H__

#include <e32def.h>

class DMMCMediaChange;

// iOcrVoltages has the bits of the card's operation conditions register for the voltages of the supply
struct TMciSupply {
	TUint32 iOcrVoltages;
	TInt iMaxCurrentUa;
};

// Provided by the board
const TMciSupply& MciBoardSupply();
void MciBoardSetPower(TBool aOn);
DMMCMediaChange* MciBoardNewMediaChange(TInt aMcId);

#endif
