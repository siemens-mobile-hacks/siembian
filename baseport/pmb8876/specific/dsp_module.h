#ifndef PMB8876_DSP_MODULE_H
#define PMB8876_DSP_MODULE_H

#include <e32def.h>

struct TDspJTabModule {
	TUint16 iJob;
	TUint16 iEntry;
	const TUint16* iProgram;
	TInt iWords;

	TInt WriteData(TUint16 aAddress, const TUint16* aData, TInt aWords) const;
	TInt SetInstalled(TBool aInstall) const;
};

#endif
