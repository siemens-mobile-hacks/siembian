#include <d32comm.h>
#include <e32std.h>
#include "tap.h"

const TInt KDebugPort = 0;
const TInt KIdlePort = 1;
const TInt KPayloadSize = 4096;
const TUint32 KPayloadSeed = 0x12345678;
const TInt KTransferUs = 5000000;
const TInt KQuietLineUs = 200000;
const TInt KLineSettleUs = 100000;

struct TExchange {
	TInt iConfigured;
	TInt iUnsupportedRate;
	TInt iSecondClient;
	TInt iConnected;
	TInt iReceived;
	TInt iWritten;
	TInt iVerdict;
};

static TInt WaitWithTimeout(RTimer& aTimer, TRequestStatus& aStatus, TInt aTimeoutUs) {
	TRequestStatus expired;
	aTimer.After(expired, aTimeoutUs);
	User::WaitForRequest(aStatus, expired);
	if (aStatus == KRequestPending)
		return KErrTimedOut;
	aTimer.Cancel();
	User::WaitForRequest(expired);
	return aStatus.Int();
}

static TInt Read(RBusDevComm& aPort, RTimer& aTimer, TDes8& aData, TInt aLength, TInt aTimeoutUs) {
	TRequestStatus status;
	aPort.Read(status, aData, aLength);
	TInt r = WaitWithTimeout(aTimer, status, aTimeoutUs);
	if (r == KErrTimedOut) {
		aPort.ReadCancel();
		User::WaitForRequest(status);
	}
	return r;
}

static TInt Write(RBusDevComm& aPort, RTimer& aTimer, const TDesC8& aData) {
	TRequestStatus status;
	aPort.Write(status, aData);
	TInt r = WaitWithTimeout(aTimer, status, KTransferUs);
	if (r == KErrTimedOut) {
		aPort.WriteCancel();
		User::WaitForRequest(status);
	}
	return r;
}

static void FillPayload(TDes8& aData) {
	TUint32 state = KPayloadSeed;
	for (TInt i = 0; i < KPayloadSize; ++i) {
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		aData.Append(static_cast<TUint8>(state));
	}
}

// The host repeats '?' until it gets '!'. The questions already on the way are drained before the test data.
static TInt ConnectHost(RBusDevComm& aPort, RTimer& aTimer) {
	TBuf8<1> request;
	TInt r = Read(aPort, aTimer, request, 1, KTransferUs);
	if (r != KErrNone)
		return r;
	if (request != _L8("?"))
		return KErrCorrupt;

	r = Write(aPort, aTimer, _L8("!"));
	while (r == KErrNone)
		r = Read(aPort, aTimer, request, 1, KQuietLineUs);
	return r == KErrTimedOut ? KErrNone : r;
}

static TInt ReceivePayload(RBusDevComm& aPort, RTimer& aTimer, TDes8& aData) {
	TRequestStatus status;
	aPort.Read(status, aData, KPayloadSize);
	TInt r = Write(aPort, aTimer, _L8("R"));
	TInt received = WaitWithTimeout(aTimer, status, KTransferUs);
	if (received == KErrTimedOut) {
		aPort.ReadCancel();
		User::WaitForRequest(status);
	}
	return r != KErrNone ? r : received;
}

static TInt Configure(RBusDevComm& aPort, TBps aRate) {
	TCommConfig config;
	aPort.Config(config);
	config().iRate = aRate;
	config().iHandshake = 0;
	return aPort.SetConfig(config);
}

// The debug output is silent while the port is open, so the results are only collected here.
static void Exchange(RBusDevComm& aPort, RTimer& aTimer, const TDesC8& aExpected, TDes8& aData, TExchange& aResult) {
	RBusDevComm second;
	aResult.iSecondClient = second.Open(KDebugPort);
	second.Close();
	aResult.iUnsupportedRate = Configure(aPort, EBps75);
	aResult.iConfigured = Configure(aPort, EBps115200);
	aResult.iConnected = ConnectHost(aPort, aTimer);
	if (aResult.iConnected != KErrNone)
		return;
	aResult.iReceived = ReceivePayload(aPort, aTimer, aData);
	aResult.iWritten = Write(aPort, aTimer, aExpected);
	TBuf8<1> verdict;
	aResult.iVerdict = Read(aPort, aTimer, verdict, 1, KTransferUs);
	if (aResult.iVerdict == KErrNone && verdict != _L8("K"))
		aResult.iVerdict = KErrCorrupt;
}

static void TestHostExchange(RTimer& aTimer) {
	HBufC8* expected = HBufC8::New(KPayloadSize);
	HBufC8* received = HBufC8::New(KPayloadSize);
	Tap::Check(expected && received, "allocate the buffers");
	if (!expected || !received) {
		delete expected;
		delete received;
		return;
	}
	TPtr8 expectedData = expected->Des();
	TPtr8 receivedData = received->Des();
	FillPayload(expectedData);

	Tap::Print("# HOST-CMD: UART_EXCHANGE 115200 %d 0x%08x\n", KPayloadSize, KPayloadSeed);

	RBusDevComm port;
	TInt opened = port.Open(KDebugPort);
	TExchange result;
	Mem::Fill(&result, sizeof(result), 0xFF);
	if (opened == KErrNone) {
		Exchange(port, aTimer, *expected, receivedData, result);
		port.Close();
		User::After(KLineSettleUs);
	}

	Tap::Equal(opened, KErrNone, "open the debug port");
	Tap::Equal(result.iSecondClient, KErrInUse, "a second client cannot open the port");
	Tap::Equal(result.iUnsupportedRate, KErrNotSupported, "an unsupported rate is rejected");
	Tap::Equal(result.iConfigured, KErrNone, "configure 115200 8N1 after the rejected rate");
	Tap::Equal(result.iConnected, KErrNone, "exchange bytes with the host");
	Tap::Equal(result.iReceived, KErrNone, "receive without line errors");
	Tap::Check(receivedData == *expected, "received data matches");
	Tap::Equal(result.iWritten, KErrNone, "transmit the data back");
	Tap::Equal(result.iVerdict, KErrNone, "the host accepted the transmitted data");
	delete expected;
	delete received;
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the physical device");
	r = User::LoadLogicalDevice(_L("ecomm"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the logical device");
	RTimer timer;
	Tap::Equal(timer.CreateLocal(), KErrNone, "create the timer");

	RBusDevComm idle;
	r = idle.Open(KIdlePort);
	Tap::Equal(r, KErrNone, "open the other port");
	if (r != KErrNone)
		return Tap::Finish();
	TRequestStatus idleStatus;
	TBuf8<1> idleData;
	idle.Read(idleStatus, idleData, 1);

	TestHostExchange(timer);

	Tap::Equal(idleStatus.Int(), KRequestPending, "traffic does not complete a read of the other port");
	idle.ReadCancel();
	User::WaitForRequest(idleStatus);
	Tap::Equal(idleStatus.Int(), KErrCancel, "cancel the pending read");
	idle.Close();
	timer.Close();
	return Tap::Finish();
}
