#ifndef __PMB8876_MCI_H__
#define __PMB8876_MCI_H__

#include <e32def.h>

// Provided by the board: the card supply switch and the card detect line
void MciBoardSetPower(TBool aOn);
TBool MciBoardCardPresent();

#endif
