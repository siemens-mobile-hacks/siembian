#ifndef __FBSCLIENT_H__
#define __FBSCLIENT_H__

#include <e32base.h>

// The part of the font and bitmap client that Simba uses. The names and the layout follow fbs.h and gdi.h.
IMPORT_C TInt FbsStartup();

enum TDisplayMode {
	EGray256 = 4,
	EColor64K = 7
};

enum TBitmapfileCompression {
	ENoBitmapCompression = 0,
	EByteRLECompression = 1,
	ESixteenBitRLECompression = 3
};

struct SEpocBitmapHeader {
	TInt iBitmapSize;
	TInt iStructSize;
	TSize iSizeInPixels;
	TSize iSizeInTwips;
	TInt iBitsPerPixel;
	TInt iColor;
	TInt iPaletteEntries;
	TInt iCompression;
};

__ASSERT_COMPILE(sizeof(SEpocBitmapHeader) == 40);

class RFbsSession {
public:
	IMPORT_C static TInt Connect();
	IMPORT_C static void Disconnect();
};

class CFbsBitmap : public CBase {
public:
	IMPORT_C CFbsBitmap();
	IMPORT_C ~CFbsBitmap();
	IMPORT_C TInt Create(const TSize& aSize, TDisplayMode aMode);
	IMPORT_C SEpocBitmapHeader Header() const;
	IMPORT_C void LockHeap(TBool aAlways) const;
	IMPORT_C void UnlockHeap(TBool aAlways) const;
	IMPORT_C TUint32* DataAddress() const;
	IMPORT_C TSize SizeInPixels() const;

private:
	RFbsSession* iFbs;
	TAny* iAddressPointer;
	TUint32 iFlags;
	TInt iHandle;
	TInt iServerHandle;
};

__ASSERT_COMPILE(sizeof(CFbsBitmap) == 24);

#endif
