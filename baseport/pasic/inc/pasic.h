#ifndef __PASIC_H__
#define __PASIC_H__

#include <e32def.h>

class Pasic {
public:
	IMPORT_C static TInt ReadRegister(TUint aRegister, TUint8& aValue);
	IMPORT_C static TInt WriteRegister(TUint aRegister, TUint8 aValue);
	IMPORT_C static TInt ModifyRegister(TUint aRegister, TUint8 aClearMask, TUint8 aSetMask);
};

#endif
