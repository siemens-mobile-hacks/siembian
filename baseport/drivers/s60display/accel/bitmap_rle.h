#ifndef __S60DISPLAY_BITMAP_RLE_H__
#define __S60DISPLAY_BITMAP_RLE_H__

#include <e32std.h>

template<class T>
static TBool DecodeBitmapRuns(const TUint8* aData, TInt aBytes, T* aDest, TInt aPixels) {
	while (aPixels > 0) {
		if (aBytes < 1)
			return EFalse;
		TInt code = static_cast<TInt8>(*aData++);
		--aBytes;
		TInt count = code < 0 ? -code : code + 1;
		TInt bytes = (code < 0 ? count : 1) * sizeof(T);
		if (count > aPixels || bytes > aBytes)
			return EFalse;
		if (code < 0) {
			Mem::Copy(aDest, aData, bytes);
		} else {
			T pixel = aData[0];
			if (sizeof(T) == 2)
				pixel |= aData[1] << 8;
			for (TInt i = 0; i < count; ++i)
				aDest[i] = pixel;
		}
		aPixels -= count;
		aDest += count;
		aData += bytes;
		aBytes -= bytes;
	}
	return ETrue;
}

#endif
