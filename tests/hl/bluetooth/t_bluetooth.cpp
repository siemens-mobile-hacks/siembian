#include <e32property.h>
#include "esockclient.h"
#include "hci.h"
#include "tap.h"

_LIT(KPhoneName, "Simba test");
_LIT8(KPhoneName8, "Simba test");
const TUint KMessageSlots = 8;
const TUint KBluetoothFamily = 0x101;
const TUint KLinkManager = 0x99;
const TUint KLocalAddressKey = 0x10203637;
const TInt KAddressSize = 6;
const TInt KRequestTimeoutUs = 20000000;

static TInt WaitFor(TRequestStatus& aStatus) {
	RTimer timer;
	timer.CreateLocal();
	TRequestStatus expired;
	timer.After(expired, KRequestTimeoutUs);
	User::WaitForRequest(aStatus, expired);
	TInt r = KErrTimedOut;
	if (aStatus != KRequestPending) {
		r = aStatus.Int();
		timer.Cancel();
		User::WaitForRequest(expired);
	}
	timer.Close();
	return r;
}

static TInt ReadName(RHostResolver& aResolver, TDes8& aName) {
	TBuf<32> name;
	TRequestStatus status;
	aResolver.GetHostName(name, status);
	TInt r = WaitFor(status);
	aName.Copy(name);
	return r;
}

// The start of the controller completes before the stack asks it for the address.
static TInt WaitForAddress(TDes8& aAddress) {
	RProperty property;
	TInt r = property.Attach(KUidSystemCategory, KLocalAddressKey);
	if (r != KErrNone)
		return r;
	TBuf8<KAddressSize> noAddress;
	noAddress.FillZ(KAddressSize);
	TRequestStatus changed;
	do {
		property.Subscribe(changed);
		r = property.Get(aAddress);
		if (r == KErrNone && aAddress.Length() == KAddressSize && aAddress != noAddress) {
			property.Cancel();
			User::WaitForRequest(changed);
			break;
		}
		r = WaitFor(changed);
	} while (r == KErrNone);
	property.Close();
	return r;
}

static TInt SetPower(RHciPower& aPower, TBool aOn) {
	TRequestStatus status;
	aPower.SendReceive(ESetPower, TIpcArgs(aOn), status);
	return WaitFor(status);
}

static void TestController(RHciPower& aPower, RHostResolver& aResolver) {
	Tap::Equal(SetPower(aPower, ETrue), KErrNone, "start the controller");
	TBuf8<KAddressSize> address;
	Tap::Equal(WaitForAddress(address), KErrNone, "the stack reads the address of the controller");
	Tap::Equal(aResolver.SetHostName(KPhoneName), KErrNone, "write the name");
	TBuf8<32> name;
	Tap::Equal(ReadName(aResolver, name), KErrNone, "read the name");
	Tap::Equal(name, KPhoneName8, "the controller keeps the name");

	Tap::Equal(SetPower(aPower, EFalse), KErrNone, "stop the controller");
	Tap::Equal(SetPower(aPower, ETrue), KErrNone, "start the controller again");
	Tap::Equal(ReadName(aResolver, name), KErrNone, "read the name after the restart");
	Tap::Equal(name, KPhoneName8, "the stack restores the name");
	Tap::Equal(SetPower(aPower, EFalse), KErrNone, "stop the controller at the end");
}

GLDEF_C TInt E32Main() {
	RSocketServ sockets;
	TInt r = sockets.Connect(KMessageSlots);
	Tap::Equal(r, KErrNone, "connect to the socket server");
	if (r != KErrNone)
		return Tap::Finish();
	RHostResolver resolver;
	r = resolver.Open(sockets, KBluetoothFamily, KLinkManager);
	Tap::Equal(r, KErrNone, "load the Bluetooth stack");
	if (r == KErrNone) {
		RHciPower power;
		r = power.Connect();
		Tap::Equal(r, KErrNone, "the stack has started the driver");
		if (r == KErrNone)
			TestController(power, resolver);
		power.Close();
		resolver.Close();
	}
	sockets.Close();
	return Tap::Finish();
}
