#ifndef __IDENTITY_H__
#define __IDENTITY_H__

#include <e32cmn.h>

// The identity the phone's maker gave it, implemented by the board's vendor layer
class DeviceIdentity {
public:
	// The 15 digits of the IMEI, in ASCII
	IMPORT_C static TInt GetImei(TDes8& aImei);
};

#endif
