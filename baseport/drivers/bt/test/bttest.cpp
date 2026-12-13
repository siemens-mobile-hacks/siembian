#include <e32debug.h>
#include <d32comm.h>
#include "observer.h"
#include "hci.h"
#include "h4.h"

static void CheckL(TBool aCondition, TInt aLine) {
	if (!aCondition) {
		RDebug::Printf("HCI test failed on line %d", aLine);
		User::Leave(KErrCorrupt);
	}
}

static void TestEventsL(TObserver& aObserver) {
	_LIT8(KUnitKeyComplete, "\x01\x0b\x0c\x0c");
	aObserver.Event(14, KUnitKeyComplete);
	CheckL(aObserver.iCallback == 48 && aObserver.iStatus == 0x0c, __LINE__);

	const TInt rejectedCallbacks[] = { 5, 7, 8, 9, 13 };
	const TUint8 rejected[][4] = {
		{ 0x0c, 1, 0x05, 0x04 },
		{ 0x0c, 1, 0x06, 0x04 },
		{ 0x0c, 1, 0x11, 0x04 },
		{ 0x0c, 1, 0x19, 0x04 },
		{ 0x0c, 1, 0x1b, 0x04 }
	};
	for (TUint i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
		aObserver.iStatus = 0;
		aObserver.Event(15, TPtrC8(rejected[i], 4));
		CheckL(aObserver.iStatus == 0x0c && aObserver.iCallback == rejectedCallbacks[i], __LINE__);
	}

	const TInt truncatedCallbacks[] = { 73, 74, 68 };
	const TUint8 truncated[][5] = {
		{ 1, 1, 0x10, 0, 2 },
		{ 1, 3, 0x10, 0, 0xff },
		{ 1, 9, 0x10, 0, 0x12 }
	};
	for (TUint i = 0; i < sizeof(truncated) / sizeof(truncated[0]); ++i) {
		aObserver.iStatus = 0;
		aObserver.Event(14, TPtrC8(truncated[i], 5));
		CheckL(aObserver.iStatus == 0x12 && aObserver.iCallback == truncatedCallbacks[i], __LINE__);
	}
}

static void TestFragmentsL(TObserver& aObserver) {
	_LIT8(KStream, "\x02\x34\x22\x03\x00\x01\x02\x03\x04\xff\x02\xab\xcd");
	_LIT8(KPayload, "\x01\x02\x03");
	_LIT8(KVendor, "\xab\xcd");
	CH4Decoder* decoder = new(ELeave) CH4Decoder;
	CleanupStack::PushL(decoder);
	for (TInt split = 1; split < KStream().Length(); ++split) {
		aObserver.iAcl.Zero();
		aObserver.iVendor.Zero();
		decoder->ReceiveL(KStream().Left(split), aObserver);
		decoder->ReceiveL(KStream().Mid(split), aObserver);
		CheckL(aObserver.iHandle == 0x234 && aObserver.iFlags == 0x20, __LINE__);
		CheckL(aObserver.iAcl == KPayload && aObserver.iVendor == KVendor, __LINE__);
	}
	CleanupStack::PopAndDestroy(decoder);
}

class RPowerClient : public RSessionBase {
public:
	TInt Connect(TRequestStatus& aStatus) {
		return CreateSession(KServerName, TVersion(1, 0, 1), -1, EIpcSession_Unsharable, NULL, &aStatus);
	}

	using RSessionBase::SendReceive;
};

class CPowerTest : public CActive {
public:
	CPowerTest() : CActive(EPriorityStandard) {
		CActiveScheduler::Add(this);
	}

	~CPowerTest() {
		Cancel();
		iClient.Close();
	}

	void ConnectL() {
		User::LeaveIfError(iClient.Connect(iStatus));
		User::LeaveIfError(Wait());
	}

	void CancelStartupL() {
		TRequestStatus startup;
		iClient.SendReceive(ESetPower, TIpcArgs(ETrue), startup);
		User::LeaveIfError(SetPower(EFalse));
		User::WaitForRequest(startup);
		CheckL(startup == KErrCancel, __LINE__);
	}

	void RestartL(RLibrary& aDll) {
		TRestartClient client;
		client.iConnect = reinterpret_cast<TPowerCall>(aDll.Lookup(7));
		client.iRestart = reinterpret_cast<TPowerCall>(aDll.Lookup(2));
		CheckL(client.iConnect && client.iRestart, __LINE__);

		RThread thread;
		User::LeaveIfError(thread.Create(_L("BtRestart"), RestartThread, KDefaultStackSize, NULL, &client));
		CleanupClosePushL(thread);
		thread.Logon(iStatus);
		thread.Resume();
		User::LeaveIfError(Wait());
		CheckL(thread.ExitType() == EExitKill, __LINE__);
		CleanupStack::PopAndDestroy(&thread);
	}

	TInt SetPower(TBool aOn) {
		iClient.SendReceive(ESetPower, TIpcArgs(aOn), iStatus);
		return Wait();
	}

private:
	typedef TInt (*TPowerCall)(RHciPower&);
	struct TRestartClient {
		TPowerCall iConnect;
		TPowerCall iRestart;
	};

	static TInt RestartThread(TAny* aContext) {
		TRestartClient& client = *static_cast<TRestartClient*>(aContext);
		RHciPower session;
		TInt r = client.iConnect(session);
		if (r != KErrNone)
			return r;
		r = client.iRestart(session);
		session.Close();
		return r;
	}

	TInt Wait() {
		SetActive();
		CActiveScheduler::Start();
		return iStatus.Int();
	}

	void RunL() {
		CActiveScheduler::Stop();
	}

	void DoCancel() {
		iClient.Close();
	}

	RPowerClient iClient;
};

typedef void (RBusDevComm::*TCancelRequest)();

static void WaitForPortL(RBusDevComm& aPort, TRequestStatus& aRequest, TCancelRequest aCancel) {
	RTimer timer;
	TInt r = timer.CreateLocal();
	if (r != KErrNone) {
		(aPort.*aCancel)();
		User::WaitForRequest(aRequest);
		User::Leave(r);
	}
	TRequestStatus timeout;
	timer.After(timeout, 1000000);
	User::WaitForRequest(aRequest, timeout);
	if (aRequest == KRequestPending) {
		(aPort.*aCancel)();
		User::WaitForRequest(aRequest);
		r = KErrTimedOut;
	} else {
		timer.Cancel();
		User::WaitForRequest(timeout);
		r = aRequest.Int();
	}
	timer.Close();
	User::LeaveIfError(r);
}

class TBlockedPort : public MH4Observer {
public:
	TBool IsPowered() const {
		return ETrue;
	}

	void TransportFailed(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}

	TInt iError;
};

static void TestBlockedWriterL(RBusDevComm& aPort) {
	TBlockedPort port = TBlockedPort();
	CWriter* writer = new(ELeave) CWriter(port, aPort);
	CleanupStack::PushL(writer);
	writer->ConstructL();
	_LIT8(KPacket, "\x01\x03\x0c\x00");
	for (TInt i = 0; i < KH4QueueCapacity; ++i)
		User::LeaveIfError(writer->Send(KPacket));
	CheckL(writer->Send(KPacket) == KErrOverflow, __LINE__);
	CActiveScheduler::Start();
	CheckL(port.iError == KErrTimedOut, __LINE__);
	writer->Stop();
	User::LeaveIfError(writer->Send(KPacket));
	CleanupStack::PopAndDestroy(writer);
	RDebug::Printf("Blocked H4 queue and timeout OK");
}

static void TestHandshakeL(RBusDevComm& aPort) {
	TCommConfig config;
	aPort.Config(config);
	config().iHandshake = 0;
	User::LeaveIfError(aPort.SetConfig(config));
	_LIT8(KByte, "\x55");
	TRequestStatus request;
	aPort.Write(request, KByte);
	WaitForPortL(aPort, request, &RBusDevComm::WriteCancel);
	RDebug::Printf("TX without CTS OK");

	config().iHandshake = KConfigFreeRTS | KConfigObeyCTS;
	User::LeaveIfError(aPort.SetConfig(config));
	aPort.SetSignals(KSignalRTS, 0);
	config().iRate = EBps230400;
	User::LeaveIfError(aPort.SetConfig(config));
	config().iRate = EBps115200;
	User::LeaveIfError(aPort.SetConfig(config));
}

static void TestResetReplyL(RBusDevComm& aPort) {
	_LIT8(KReset, "\x01\x03\x0c\x00");
	_LIT8(KComplete, "\x04\x0e\x04\x01\x03\x0c\x00");
	TRequestStatus request;
	aPort.Write(request, KReset);
	WaitForPortL(aPort, request, &RBusDevComm::WriteCancel);
	TBuf8<7> reply;
	aPort.Read(request, reply);
	WaitForPortL(aPort, request, &RBusDevComm::ReadCancel);
	CheckL(reply == KComplete, __LINE__);
	RDebug::Printf("Manual RTS after baud change OK");
}

static void TestPortIsolationL(CPowerTest& aPower) {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	r = User::LoadLogicalDevice(_L("ecomm"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	RBusDevComm busy;
	User::LeaveIfError(busy.Open(1));
	CleanupClosePushL(busy);
	TCommConfig config;
	busy.Config(config);
	config().iHandshake = KConfigObeyCTS;
	User::LeaveIfError(busy.SetConfig(config));
	TRequestStatus change;
	TUint signals;
	busy.NotifySignalChange(change, signals, KSignalCTS);
	WaitForPortL(busy, change, &RBusDevComm::NotifySignalChangeCancel);
	CheckL(signals == KCTSChanged, __LINE__);
	CheckL(aPower.SetPower(ETrue) != KErrNone, __LINE__);
	CheckL(!(busy.Signals() & KSignalCTS), __LINE__);

	TestBlockedWriterL(busy);
	TestHandshakeL(busy);
	RBtPower board;
	User::LeaveIfError(board.Open());
	CleanupClosePushL(board);
	board.PowerOnInResetL();
	User::After(10000);
	busy.NotifySignalChange(change, signals, KSignalCTS);
	board.ReleaseResetL();
	WaitForPortL(busy, change, &RBusDevComm::NotifySignalChangeCancel);
	CheckL(signals == (KCTSChanged | KSignalCTS), __LINE__);
	TestResetReplyL(busy);
	busy.NotifySignalChange(change, signals, KSignalCTS);
	CleanupStack::PopAndDestroy(&board);
	WaitForPortL(busy, change, &RBusDevComm::NotifySignalChangeCancel);
	CheckL(signals == KCTSChanged, __LINE__);
	CleanupStack::PopAndDestroy(&busy);
}

static void TestDriverL(TObserver& aObserver) {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("hci.dll")));
	CleanupClosePushL(dll);
	typedef MHciFactory* (*TFactory)();
	TFactory create = reinterpret_cast<TFactory>(dll.Lookup(1));
	CheckL(create != NULL, __LINE__);
	MHciFactory* factory = create();
	CleanupStack::PushL(factory);
	CCommands* driver = factory->NewHciL(aObserver, NULL);
	CleanupStack::PushL(driver);
	CCommand* inquiry = factory->NewCommandL(0x0401);
	CleanupStack::PushL(inquiry);
	driver->Inquiry(*inquiry, 0x9e8b33, 8, 0);
	_LIT8(KInquiry, "\x33\x8b\x9e\x08\x00");
	CheckL(inquiry->iPacket.Mid(4) == KInquiry, __LINE__);
	CheckL(driver->Opcode(*inquiry) == 0x0401, __LINE__);
	CleanupStack::PopAndDestroy(inquiry);

	_LIT8(KPayload, "\x01\x02\x03");
	_LIT8(KAcl, "\x02\x34\x22\x03\x00\x01\x02\x03");
	_LIT8(KSco, "\x03\x34\x02\x03\x01\x02\x03");
	CDataFrame* acl = factory->NewAclL(KPayload().Length());
	CleanupStack::PushL(acl);
	driver->FormatAcl(*acl, 0x234, 2, KPayload);
	CheckL(acl->iPacket == KAcl && driver->Handle(*acl) == 0x234, __LINE__);
	CleanupStack::PopAndDestroy(acl);
	CDataFrame* sco = factory->NewScoL(KPayload().Length());
	CleanupStack::PushL(sco);
	driver->FormatSco(*sco, 0x234, KPayload);
	CheckL(sco->iPacket == KSco && driver->Handle(*sco) == 0x234, __LINE__);
	CleanupStack::PopAndDestroy(sco);

	CPowerTest* power = new(ELeave) CPowerTest;
	CleanupStack::PushL(power);
	power->ConnectL();
	TestPortIsolationL(*power);
	power->CancelStartupL();

	CCommand* version = factory->NewCommandL(0x1001);
	CleanupStack::PushL(version);
	for (TInt pass = 0; pass < 2; ++pass) {
		User::LeaveIfError(power->SetPower(ETrue));
		if (!pass) {
			TInt starts = aObserver.iStarts;
			power->RestartL(dll);
			CheckL(aObserver.iStarts == starts + 1, __LINE__);
		}
		CheckL(aObserver.iPower == 0 && aObserver.iChannels == 7 && aObserver.iCredits == 1, __LINE__);
		aObserver.iWaiting = ETrue;
		aObserver.iInjectError = EFalse;
		aObserver.iStatus = KErrNotReady;
		User::LeaveIfError(driver->Send(*version));
		CActiveScheduler::Start();
		CheckL(!aObserver.iStatus && aObserver.iVersion.iLmp.iManufacturer == 13, __LINE__);
		CheckL(aObserver.iVersion.iLmp.iSubversion == 0x0e1b, __LINE__);
		if (!pass) {
			aObserver.iInjectError = ETrue;
			User::LeaveIfError(driver->Send(*version));
			CActiveScheduler::Start();
			CheckL(aObserver.iFailed && driver->Send(*version) == KErrNotReady, __LINE__);
		} else {
			User::LeaveIfError(power->SetPower(EFalse));
		}
		CheckL(aObserver.iPower == 1 && !aObserver.iChannels, __LINE__);
		RDebug::Printf("BRF6150 v007 OK");
	}
	CleanupStack::PopAndDestroy(5, &dll);
}

static void TestL() {
	CActiveScheduler* scheduler = new(ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	TObserver observer = TObserver();
	TestEventsL(observer);
	TestFragmentsL(observer);
	TestDriverL(observer);
	CleanupStack::PopAndDestroy(scheduler);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	RDebug::Printf("Bluetooth result %d", r);
	return r;
}
