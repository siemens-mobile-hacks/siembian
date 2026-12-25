#include <d32comm.h>
#include <e32std.h>
#include <drivers/btpower.h>
#include "camera.h"
#include "tap.h"

const TInt KResetHoldUs = 10000;
const TInt KAnswerTimeoutUs = 2000000;
const TInt KSilenceUs = 300000;
const TInt KRestartCount = 3;

_LIT8(KHciReset, "\x01\x03\x0c\x00");
_LIT8(KHciResetDone, "\x04\x0e\x04\x01\x03\x0c\x00");

static TInt AskController(RBusDevComm& aPort, RTimer& aTimer, TInt aTimeoutUs) {
	TRequestStatus written;
	TRequestStatus received;
	TRequestStatus expired;
	TBuf8<16> event;
	aPort.Read(received, event, KHciResetDone().Length());
	aPort.Write(written, KHciReset);
	aTimer.After(expired, aTimeoutUs);
	User::WaitForRequest(received, expired);
	TInt r = KErrTimedOut;
	if (received == KRequestPending) {
		aPort.ReadCancel();
		User::WaitForRequest(received);
	} else {
		r = received.Int();
		aTimer.Cancel();
		User::WaitForRequest(expired);
	}
	aPort.WriteCancel();
	User::WaitForRequest(written);
	if (r != KErrNone)
		return r;
	return event == KHciResetDone ? KErrNone : KErrCorrupt;
}

static TInt ResetController(RBtPower& aPower, RBusDevComm& aPort, RTimer& aTimer) {
	TRAPD(r, aPower.PowerOnInResetL());
	if (r != KErrNone)
		return r;
	User::AfterHighRes(KResetHoldUs);
	TRAP(r, aPower.ReleaseResetL());
	return r == KErrNone ? AskController(aPort, aTimer, KAnswerTimeoutUs) : r;
}

static TInt OpenPort(RBusDevComm& aPort, TInt aUnit) {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	if (r == KErrNone || r == KErrAlreadyExists)
		r = User::LoadLogicalDevice(_L("ecomm"));
	if (r == KErrNone || r == KErrAlreadyExists)
		r = aPort.Open(aUnit);
	if (r != KErrNone)
		return r;
	TCommConfig config;
	aPort.Config(config);
	config().iRate = EBps115200;
	config().iHandshake = KConfigObeyCTS;
	return aPort.SetConfig(config);
}

// The camera and the power management chip share the I2C controller on different pins.
static void TestBesideCamera(RBtPower& aPower, RBusDevComm& aPort, RTimer& aTimer) {
	TInt r = User::LoadLogicalDevice(_L("sgcamera"));
	RSgCamera camera;
	if (r == KErrNone || r == KErrAlreadyExists)
		r = camera.Open();
	if (r == KErrNone) {
		TRequestStatus status;
		camera.PowerOn(status);
		User::WaitForRequest(status);
		r = status.Int();
	}
	Tap::Equal(r, KErrNone, "switch the camera on");
	Tap::Equal(ResetController(aPower, aPort, aTimer), KErrNone, "the controller answers beside the camera");
	aPower.PowerOff();
	camera.Close();
}

GLDEF_C TInt E32Main() {
	RBtPower power;
	TInt r = power.Open();
	if (r == KErrNotSupported) {
		Tap::Skip("bluetooth", "the board has another controller");
		return Tap::Finish();
	}
	Tap::Equal(r, KErrNone, "open the driver");
	if (r != KErrNone)
		return Tap::Finish();
	RBtPower second;
	Tap::Equal(second.Open(), KErrInUse, "the controller has one owner");

	RTimer timer;
	RBusDevComm port;
	TInt unit = 0;
	TRAP(r, unit = power.UartUnitL());
	if (r == KErrNone)
		r = OpenPort(port, unit);
	if (r == KErrNone)
		r = timer.CreateLocal();
	Tap::Equal(r, KErrNone, "open the port of the controller");
	if (r != KErrNone)
		return Tap::Finish();
	TRAP(r, power.ReleaseResetL());
	Tap::Equal(r, KErrNotReady, "no release from reset without power");
	TInt answered = 0;
	for (TInt i = 0; i < KRestartCount; ++i) {
		r = ResetController(power, port, timer);
		if (r == KErrNone)
			++answered;
		else
			Tap::Print("    # start %d: %d\n", i, r);
		if (i == 0) {
			TRAP(r, power.PowerOnInResetL());
			Tap::Equal(r, KErrInUse, "the controller is on already");
		}
		power.PowerOff();
	}
	Tap::Equal(answered, KRestartCount, "the controller answers after every start");
	Tap::Equal(AskController(port, timer, KSilenceUs), KErrTimedOut, "the controller is silent without power");
	TestBesideCamera(power, port, timer);
	timer.Close();
	port.Close();
	power.Close();
	return Tap::Finish();
}
