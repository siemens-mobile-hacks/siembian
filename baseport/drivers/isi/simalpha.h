#ifndef __SIMALPHA_H__
#define __SIMALPHA_H__

#include <kernel/kernel.h>

class TSimAlpha {
public:
	TInt EncodeName(TDes8& aName) const;
	TInt DecodeName(const TDesC8& aName);
	TUint16 iName[255];
	TInt iNameLength;
};

#endif
