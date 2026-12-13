#include <e32base.h>
#include <e32debug.h>
#include <d32comm.h>

const TInt KTransferSize = 16384;

static void TestL() {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	r = User::LoadLogicalDevice(_L("ecomm"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);

	HBufC8* data = HBufC8::NewLC(KTransferSize);
	data->Des().Fill('Z', KTransferSize);
	RBusDevComm port;
	User::LeaveIfError(port.Open(0));
	CleanupClosePushL(port);
	TRequestStatus status;
	port.Write(status, *data);
	RDebug::Printf("UART busy");
	User::WaitForRequest(status);
	User::LeaveIfError(status.Int());
	CleanupStack::PopAndDestroy(2, data);

	r = port.Open(0);
	if (r == KErrNone)
		port.Close();
	if (r != KErrNotReady)
		User::Leave(KErrCorrupt);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	RDebug::Printf("UART TX result %d", r);
	return r;
}
