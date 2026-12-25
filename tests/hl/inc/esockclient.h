#ifndef __ESOCKCLIENT_H__
#define __ESOCKCLIENT_H__

#include <e32std.h>

// The part of the socket client that the tests use. The names follow es_sock.h.
class RSocketServ : public RSessionBase {
public:
	IMPORT_C RSocketServ();
	IMPORT_C TInt Connect(TUint aMessageSlots);
};

class RHostResolver : public RSubSessionBase {
public:
	IMPORT_C TInt Open(RSocketServ& aServer, TUint aAddressFamily, TUint aProtocol);
	IMPORT_C void Close();
	IMPORT_C void GetHostName(TDes& aName, TRequestStatus& aStatus);
	IMPORT_C TInt SetHostName(const TDesC& aName);
};

#endif
