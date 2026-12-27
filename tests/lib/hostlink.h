#ifndef __HOSTLINK_H__
#define __HOSTLINK_H__

#include <d32comm.h>
#include <e32std.h>

const TInt KDebugPort = 0;

// The debug port as a two-way line to the host runner. The debug output is silent while the link is open.
class HostLink {
public:
	static TInt Run(const char* aCommand);
	// Tests that erase data or need the emulator ask this first. No answer means a phone.
	static TBool IsEmulator();
	static TBool StartsFromFlash();
	static TInt LoadDrivers();

	TInt Open();
	void Close();
	TInt Connect();
	TInt Configure(TBps aRate);
	TInt Read(TDes8& aData, TInt aLength, TInt aTimeoutUs);
	TInt Write(const TDesC8& aData);
	// Tells the host that the test listens, then reads what the host sends.
	TInt Request(TDes8& aData, TInt aLength);
	TInt ReadVerdict();
private:
	TInt Wait(TRequestStatus& aStatus, TInt aTimeoutUs);
	RBusDevComm iPort;
	RTimer iTimer;
};

#endif
