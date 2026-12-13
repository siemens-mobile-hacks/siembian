#include <e32base.h>
#include <e32debug.h>
#include <d32comm.h>
#include <d32resmanus.h>

static TUint ClientCountL(RBusDevResManUs& aManager) {
	TUint count;
	User::LeaveIfError(aManager.GetNoOfClients(count, ETrue, EFalse));
	return count;
}

static void TestL() {
	TInt r = User::LoadPhysicalDevice(_L("euart"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	r = User::LoadLogicalDevice(_L("ecomm"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);

	RBusDevResManUs manager;
	TBuf8<16> name(_L8("UartVoteTest"));
	User::LeaveIfError(manager.Open(name));
	CleanupClosePushL(manager);
	TUint initial = ClientCountL(manager);
	for (TInt i = 0; i < 2; ++i) {
		RBusDevComm uart0;
		User::LeaveIfError(uart0.Open(0));
		CleanupClosePushL(uart0);
		RBusDevComm uart1;
		User::LeaveIfError(uart1.Open(1));
		CleanupClosePushL(uart1);
		TUint active = ClientCountL(manager);
		CleanupStack::PopAndDestroy(2, &uart0);
		TUint closed = ClientCountL(manager);
		RDebug::Printf("Resource clients: %u -> %u -> %u", initial, active, closed);
		if (active != initial + 2 || closed != initial)
			User::Leave(KErrCorrupt);
	}
	CleanupStack::PopAndDestroy(&manager);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	RDebug::Printf("UART vote result %d", r);
	return r;
}
