#ifndef __SPLIT_EQ_H__
#define __SPLIT_EQ_H__

#include <e32cmn.h>

class TSplitEq {
public:
	TInt Fit(const TInt (&aGainQ12)[5]);
	TBool Invert(TUint16* aBuffer, TInt aWords) const;
	TInt iPass[2];
	TInt iLow[2];
	TInt16 iWords[3][6];
};

#endif
