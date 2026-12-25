#include "hci.h"
#include "quietobserver.h"
#include "tap.h"
#include "wire.h"

const TUint KControllerManufacturer = 13;
const TInt KRestartCount = 3;
_LIT8(KControllerName, "Simba test");
const TUint KAllChannels = ECommandChannel | EAclChannel | EScoChannel;

extern "C" IMPORT_C MHciFactory* NewHciFactoryL();

class TStackObserver : public TQuietObserver {
public:
	TStackObserver() : iCredits(0), iChannels(0), iPower(EControllerOff), iNameResult(KErrNotReady),
		iVersionResult(KErrNotReady) {
	}
	void Credits(TUint aCredits) {
		iCredits = aCredits;
	}
	void Channels(TUint aChannels) {
		iChannels = aChannels;
	}
	void Power(TInt aPower) {
		iPower = aPower;
	}
	void WriteName(TInt aStatus) {
		iNameResult = aStatus;
		CActiveScheduler::Stop();
	}
	void ReadName(TInt aStatus, const TDesC8& aName) {
		iNameResult = aStatus;
		iName = aName;
		CActiveScheduler::Stop();
	}
	void Version(TInt aStatus, TLocalVersion aVersion) {
		iVersionResult = aStatus;
		iVersion = aVersion;
		CActiveScheduler::Stop();
	}

	TUint iCredits;
	TUint iChannels;
	TInt iPower;
	TInt iNameResult;
	TBuf8<248> iName;
	TInt iVersionResult;
	TLocalVersion iVersion;
};

class RPowerSession : public RSessionBase {
public:
	using RSessionBase::SendReceive;
	void Connect(TRequestStatus& aStatus) {
		TInt r = CreateSession(KServerName, TVersion(1, 0, 1), -1, EIpcSession_Unsharable, NULL, &aStatus);
		if (r != KErrNone) {
			TRequestStatus* status = &aStatus;
			User::RequestComplete(status, r);
		}
	}
};

// The server runs in the same thread, so a request has to wait in the active scheduler.
class CPowerRequest : public CActive {
public:
	CPowerRequest() : CActive(EPriorityStandard) {
		CActiveScheduler::Add(this);
	}
	~CPowerRequest() {
		Cancel();
	}
	TInt Connect(RPowerSession& aSession) {
		aSession.Connect(iStatus);
		SetActive();
		return Wait();
	}
	void Start(RPowerSession& aSession, TPowerRequest aFunction, const TIpcArgs& aArgs = TIpcArgs()) {
		aSession.SendReceive(aFunction, aArgs, iStatus);
		SetActive();
	}
	TInt Wait() {
		iWaiting = ETrue;
		while (IsActive())
			CActiveScheduler::Start();
		iWaiting = EFalse;
		return iStatus.Int();
	}
	TInt Run(RPowerSession& aSession, TPowerRequest aFunction, const TIpcArgs& aArgs = TIpcArgs()) {
		Start(aSession, aFunction, aArgs);
		return Wait();
	}

private:
	void RunL() {
		if (iWaiting)
			CActiveScheduler::Stop();
	}
	void DoCancel() {
	}
	TBool iWaiting;
};

struct TBluetooth {
	MHciFactory* iFactory;
	TStackObserver iObserver;
	CCommands* iHci;
	CCommand* iReadVersion;
	RPowerSession iSession;
	RPowerSession iOther;
	CPowerRequest* iRequest;
	CPowerRequest* iNotification;
};

// Returns the power state that the server reports to its clients, or an error.
static TInt GetPower(TBluetooth& aBluetooth) {
	TPckgBuf<TInt> power(KErrNotReady);
	TInt r = aBluetooth.iRequest->Run(aBluetooth.iOther, EGetPower, TIpcArgs(&power));
	return r == KErrNone ? power() : r;
}

static TInt ReadVersion(TBluetooth& aBluetooth) {
	aBluetooth.iObserver.iVersionResult = KErrNotReady;
	TInt r = aBluetooth.iHci->Send(*aBluetooth.iReadVersion);
	if (r != KErrNone)
		return r;
	CActiveScheduler::Start();
	if (aBluetooth.iObserver.iVersionResult != KErrNone)
		return aBluetooth.iObserver.iVersionResult;
	return aBluetooth.iObserver.iVersion.iLmp.iManufacturer == KControllerManufacturer ? KErrNone : KErrCorrupt;
}

static TInt SendNameCommand(TBluetooth& aBluetooth, CCommand& aCommand) {
	TInt r = aBluetooth.iHci->Send(aCommand);
	if (r != KErrNone)
		return r;
	CActiveScheduler::Start();
	return aBluetooth.iObserver.iNameResult;
}

static void TestNameL(TBluetooth& aBluetooth) {
	CCommand* write = aBluetooth.iFactory->NewCommandL(EOpWriteName);
	CCommand* read = aBluetooth.iFactory->NewCommandL(EOpReadName);
	aBluetooth.iHci->WriteName(*write, KControllerName);
	aBluetooth.iHci->ReadName(*read);
	Tap::Equal(SendNameCommand(aBluetooth, *write), KErrNone, "write the name of the controller");
	Tap::Equal(SendNameCommand(aBluetooth, *read), KErrNone, "read the name of the controller");
	Tap::Equal(aBluetooth.iObserver.iName, KControllerName, "the name is complete");
	delete read;
	delete write;
}

static void TestBusyPortL(TBluetooth& aBluetooth) {
	RBtPower power;
	User::LeaveIfError(power.Open());
	TInt unit = power.UartUnitL();
	power.Close();
	RH4Uart port;
	port.OpenL(unit, EBps115200);
	Tap::Equal(aBluetooth.iRequest->Run(aBluetooth.iSession, ESetPower, TIpcArgs(ETrue)), KErrInUse,
		"no start with a busy port");
	Tap::Equal(GetPower(aBluetooth), EFalse, "the controller stays off");
	port.Close();
}

static void TestPowerL(TBluetooth& aBluetooth) {
	CPowerRequest& request = *aBluetooth.iRequest;
	CPowerRequest& notification = *aBluetooth.iNotification;
	const TStackObserver& stack = aBluetooth.iObserver;
	Tap::Equal(aBluetooth.iHci->Send(*aBluetooth.iReadVersion), KErrNotReady, "no commands before the start");

	notification.Start(aBluetooth.iOther, ENotifyPower);
	Tap::Equal(request.Run(aBluetooth.iSession, ESetPower, TIpcArgs(ETrue)), KErrNone, "start the controller");
	Tap::Equal(GetPower(aBluetooth), ETrue, "the controller is on");
	Tap::Check(stack.iPower == EControllerOn && stack.iChannels == KAllChannels && stack.iCredits == 1,
		"the stack learns that it can send");
	Tap::Equal(notification.Wait(), EControllerOn, "another client learns about the start");
	Tap::Equal(ReadVersion(aBluetooth), KErrNone, "read the version of the controller");
	TestNameL(aBluetooth);
	Tap::Equal(request.Run(aBluetooth.iSession, ESetPower, TIpcArgs(ETrue)), KErrNone, "a second start changes nothing");

	notification.Start(aBluetooth.iOther, ENotifyPower);
	Tap::Equal(request.Run(aBluetooth.iSession, ESetPower, TIpcArgs(EFalse)), KErrNone, "stop the controller");
	Tap::Equal(GetPower(aBluetooth), EFalse, "the controller is off");
	Tap::Check(stack.iPower == EControllerOff && stack.iChannels == 0, "the stack learns that it cannot send");
	Tap::Equal(notification.Wait(), EControllerOff, "another client learns about the stop");

	notification.Start(aBluetooth.iOther, ENotifyPower);
	Tap::Equal(request.Run(aBluetooth.iOther, ECancelNotify), KErrNone, "cancel a notification");
	Tap::Equal(notification.Wait(), KErrCancel, "the notification ends");
}

static void TestRestart(TBluetooth& aBluetooth) {
	CPowerRequest& request = *aBluetooth.iRequest;
	CPowerRequest& start = *aBluetooth.iNotification;
	start.Start(aBluetooth.iOther, ESetPower, TIpcArgs(ETrue));
	Tap::Equal(request.Run(aBluetooth.iSession, ESetPower, TIpcArgs(ETrue)), KErrInUse, "one start at a time");
	Tap::Equal(request.Run(aBluetooth.iSession, ESetPower, TIpcArgs(EFalse)), KErrNone, "stop during the start");
	Tap::Equal(start.Wait(), KErrCancel, "the start is cancelled");
	Tap::Equal(GetPower(aBluetooth), EFalse, "a cancelled start leaves the controller off");

	TInt working = 0;
	for (TInt i = 0; i < KRestartCount; ++i) {
		TInt r = request.Run(aBluetooth.iSession, ERestart);
		if (r == KErrNone)
			r = ReadVersion(aBluetooth);
		if (r == KErrNone)
			++working;
		else
			Tap::Print("    # restart %d: %d\n", i, r);
	}
	Tap::Equal(working, KRestartCount, "the controller works after every restart");
}

static void TestBluetoothL() {
	CActiveScheduler* scheduler = new(ELeave) CActiveScheduler;
	CActiveScheduler::Install(scheduler);
	TBluetooth bluetooth;
	MHciFactory* factory = NewHciFactoryL();
	bluetooth.iFactory = factory;
	bluetooth.iHci = factory->NewHciL(bluetooth.iObserver, NULL);
	bluetooth.iReadVersion = factory->NewCommandL(EOpReadVersion);
	bluetooth.iRequest = new(ELeave) CPowerRequest;
	bluetooth.iNotification = new(ELeave) CPowerRequest;
	Tap::Equal(bluetooth.iRequest->Connect(bluetooth.iSession), KErrNone, "connect to the power server");
	Tap::Equal(bluetooth.iRequest->Connect(bluetooth.iOther), KErrNone, "connect another client");

	TestBusyPortL(bluetooth);
	TestPowerL(bluetooth);
	TestRestart(bluetooth);

	bluetooth.iOther.Close();
	bluetooth.iSession.Close();
	delete bluetooth.iNotification;
	delete bluetooth.iRequest;
	delete bluetooth.iReadVersion;
	delete bluetooth.iHci;
	delete factory;
	delete scheduler;
}

GLDEF_C TInt E32Main() {
	RBtPower power;
	TInt r = power.Open();
	power.Close();
	if (r == KErrNotSupported) {
		Tap::Skip("hci", "the board has another controller");
		return Tap::Finish();
	}
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TRAP(r, TestBluetoothL());
	Tap::Equal(r, KErrNone, "no call leaves");
	delete cleanup;
	return Tap::Finish();
}
