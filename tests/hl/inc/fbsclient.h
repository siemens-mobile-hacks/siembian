#ifndef __FBSCLIENT_H__
#define __FBSCLIENT_H__

#include <e32base.h>

// The part of the font and bitmap client that the tests use. The names follow fbs.h.
IMPORT_C TInt FbsStartup();

class RFbsSession {
public:
	IMPORT_C static TInt Connect();
	IMPORT_C static void Disconnect();
};

class CFbsBitmap : public CBase {
public:
	IMPORT_C void LockHeap(TBool aAlways) const;
	IMPORT_C void UnlockHeap(TBool aAlways) const;
	IMPORT_C TUint32* DataAddress() const;
	IMPORT_C TSize SizeInPixels() const;
};

#endif
