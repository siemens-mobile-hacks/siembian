#ifndef __SIM_TRANSPORT_H__
#define __SIM_TRANSPORT_H__

#include <e32cmn.h>

struct TSimCommandHeader {
	TUint8 iClass;
	TUint8 iInstruction;
	TUint8 iP1;
	TUint8 iP2;
};

// The T=0 link to the SIM card. It has one owner: PowerOn returns KErrInUse until the owner calls PowerOff.
// The calls block; make them from a thread in a critical section.
class SimTransport {
public:
	// Returns KErrNotFound when no card answers
	IMPORT_C static TInt PowerOn();
	IMPORT_C static void PowerOff();
	// Sends aSend or receives aReceive.Length() bytes; returns the status words or an error
	IMPORT_C static TInt Exchange(const TSimCommandHeader& aHeader, const TDesC8& aSend, TDes8& aReceive);
};

#endif
