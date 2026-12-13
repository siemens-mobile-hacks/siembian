#ifndef __PMB8876_MCI_H__
#define __PMB8876_MCI_H__

#include <e32def.h>

class DMMCMediaChange;

extern const TUint32 KMciBoardFlags;
void MciBoardSetPower(TBool aOn);
DMMCMediaChange* MciBoardNewMediaChange(TInt aMcId);

#endif
