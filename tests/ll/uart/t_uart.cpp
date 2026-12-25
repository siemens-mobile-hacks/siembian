#include <e32std.h>
#include "hostlink.h"
#include "tap.h"

const TInt KIdlePort = 1;
const TInt KPayloadSize = 4096;
const TUint32 KPayloadSeed = 0x12345678;

struct TExchange {
	TInt iConfigured;
	TInt iUnsupportedRate;
	TInt iSecondClient;
	TInt iConnected;
	TInt iReceived;
	TInt iWritten;
	TInt iVerdict;
};

static void FillPayload(TDes8& aData) {
	TUint32 state = KPayloadSeed;
	for (TInt i = 0; i < KPayloadSize; ++i) {
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		aData.Append(static_cast<TUint8>(state));
	}
}

// The debug output is silent while the port is open, so the results are only collected here.
static void Exchange(HostLink& aLink, const TDesC8& aExpected, TDes8& aData, TExchange& aResult) {
	RBusDevComm second;
	aResult.iSecondClient = second.Open(KDebugPort);
	second.Close();
	aResult.iUnsupportedRate = aLink.Configure(EBps75);
	aResult.iConfigured = aLink.Configure(EBps115200);
	aResult.iConnected = aLink.Connect();
	if (aResult.iConnected != KErrNone)
		return;
	aResult.iReceived = aLink.Request(aData, KPayloadSize);
	aResult.iWritten = aLink.Write(aExpected);
	aResult.iVerdict = aLink.ReadVerdict();
}

static void TestHostExchange() {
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

	HostLink link;
	TInt opened = link.Open();
	TExchange result;
	Mem::Fill(&result, sizeof(result), 0xFF);
	if (opened == KErrNone) {
		Exchange(link, *expected, receivedData, result);
		link.Close();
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
	Tap::Equal(HostLink::LoadDrivers(), KErrNone, "load the serial drivers");
	RBusDevComm idle;
	TInt r = idle.Open(KIdlePort);
	Tap::Equal(r, KErrNone, "open the other port");
	if (r != KErrNone)
		return Tap::Finish();
	TRequestStatus idleStatus;
	TBuf8<1> idleData;
	idle.Read(idleStatus, idleData, 1);

	TestHostExchange();

	Tap::Equal(idleStatus.Int(), KRequestPending, "traffic does not complete a read of the other port");
	idle.ReadCancel();
	User::WaitForRequest(idleStatus);
	Tap::Equal(idleStatus.Int(), KErrCancel, "cancel the pending read");
	idle.Close();
	return Tap::Finish();
}
