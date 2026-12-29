#ifndef __BITMAPACCESS_H__
#define __BITMAPACCESS_H__

#include "fbsclient.h"

// The part of the bitmap GDI that Simba uses. The names and the layout follow graphicsaccelerator.h.
struct TAcceleratedBitmapInfo {
	TDisplayMode iDisplayMode;
	TUint8* iAddress;
	TSize iSize;
	TInt iLinePitch;
	TInt iPixelShift;
	TUint32 iPhysicalAddress;
};

struct TBitmapLockCount {
	TInt iCount;
};

class TAcceleratedBitmapSpec {
public:
	enum TAcceleratedBitmapType {
		EFbsBitmap = 1
	};
	IMPORT_C TInt GetInfo(TAcceleratedBitmapInfo& aInfo) const;
	IMPORT_C void DoLock(TBitmapLockCount& aCount);
	IMPORT_C void DoUnlock(TBitmapLockCount& aCount);

	TUint8 iType;
	TUint8 iLock;
	TUint16 iSpare;
	CFbsBitmap* iBitmap;
};

__ASSERT_COMPILE(sizeof(TAcceleratedBitmapSpec) == 8);

#endif
