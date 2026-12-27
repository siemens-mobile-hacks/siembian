#include "hostlink.h"
#include "tap.h"

const TInt KTransferUs = 5000000;
const TInt KCommandUs = 20000000;
const TInt KQuietLineUs = 200000;
const TInt KLineSettleUs = 100000;

TInt HostLink::LoadDrivers() {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	if (r == KErrNone || r == KErrAlreadyExists)
		r = User::LoadLogicalDevice(_L("ecomm"));
	return r == KErrAlreadyExists ? KErrNone : r;
}

TInt HostLink::Run(const char* aCommand) {
	TInt r = LoadDrivers();
	if (r != KErrNone)
		return r;
	Tap::Print("# HOST-CMD: %s\n", aCommand);
	HostLink link;
	r = link.Open();
	if (r != KErrNone)
		return r;
	r = link.Configure(EBps115200);
	if (r == KErrNone)
		r = link.Connect();
	if (r == KErrNone)
		r = link.Write(_L8("R"));
	if (r == KErrNone)
		r = link.ReadVerdict();
	link.Close();
	return r;
}

TBool HostLink::IsEmulator() {
	return Run("IS_EMULATOR") == KErrNone;
}

TBool HostLink::StartsFromFlash() {
	return Run("STARTS_FROM_FLASH") == KErrNone;
}

TInt HostLink::Open() {
	TInt r = iTimer.CreateLocal();
	if (r != KErrNone)
		return r;
	r = iPort.Open(KDebugPort);
	if (r != KErrNone)
		iTimer.Close();
	return r;
}

void HostLink::Close() {
	iPort.Close();
	iTimer.Close();
	User::After(KLineSettleUs);
}

TInt HostLink::Configure(TBps aRate) {
	TCommConfig config;
	iPort.Config(config);
	config().iRate = aRate;
	config().iHandshake = 0;
	return iPort.SetConfig(config);
}

TInt HostLink::Wait(TRequestStatus& aStatus, TInt aTimeoutUs) {
	TRequestStatus expired;
	iTimer.After(expired, aTimeoutUs);
	User::WaitForRequest(aStatus, expired);
	if (aStatus == KRequestPending)
		return KErrTimedOut;
	iTimer.Cancel();
	User::WaitForRequest(expired);
	return aStatus.Int();
}

TInt HostLink::Read(TDes8& aData, TInt aLength, TInt aTimeoutUs) {
	TRequestStatus status;
	iPort.Read(status, aData, aLength);
	TInt r = Wait(status, aTimeoutUs);
	if (r == KErrTimedOut) {
		iPort.ReadCancel();
		User::WaitForRequest(status);
	}
	return r;
}

TInt HostLink::Write(const TDesC8& aData) {
	TRequestStatus status;
	iPort.Write(status, aData);
	TInt r = Wait(status, KTransferUs);
	if (r == KErrTimedOut) {
		iPort.WriteCancel();
		User::WaitForRequest(status);
	}
	return r;
}

// The host repeats '?' until it gets '!'. The questions already on the way are drained before the test data.
TInt HostLink::Connect() {
	TBuf8<1> request;
	TInt r = Read(request, 1, KTransferUs);
	if (r != KErrNone)
		return r;
	if (request != _L8("?"))
		return KErrCorrupt;

	r = Write(_L8("!"));
	while (r == KErrNone)
		r = Read(request, 1, KQuietLineUs);
	return r == KErrTimedOut ? KErrNone : r;
}

TInt HostLink::Request(TDes8& aData, TInt aLength) {
	TRequestStatus status;
	iPort.Read(status, aData, aLength);
	TInt r = Write(_L8("R"));
	TInt received = Wait(status, KTransferUs);
	if (received == KErrTimedOut) {
		iPort.ReadCancel();
		User::WaitForRequest(status);
	}
	return r != KErrNone ? r : received;
}

TInt HostLink::ReadVerdict() {
	TBuf8<1> verdict;
	TInt r = Read(verdict, 1, KCommandUs);
	if (r == KErrNone && verdict != _L8("K"))
		return KErrNotSupported;
	return r;
}
