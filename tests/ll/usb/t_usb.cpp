#include <e32std.h>
#include <d32usbc.h>
#include "hostlink.h"
#include "tap.h"

const TInt KBulkBufferSize = 20000;
const TInt KControlBufferSize = 256;
const TInt KSetupSize = 8;
const TInt KPacketSize = 64;
const TInt KSessionUs = 30000000;
const TInt KCableReturnUs = 1000000;
const TInt KVendorClass = 0xFF;
const TEndpointNumber KBulkIn = EEndpoint1;
const TEndpointNumber KBulkOut = EEndpoint2;

// The vendor requests of tests/host/src/usbExchange.ts.
enum TRequest {
	ERequestStore = 1,
	ERequestLoad = 2,
	ERequestCancel = 3,
	ERequestReconnect = 4
};

struct TSession {
	TInt iConfigurations;
	TInt iReconnected;
	TInt iCancelledRead;
	TInt iCancelledWrite;
	TInt iReadAfterRemoval;
	TInt iLastState;
};

class TEcho {
public:
	TEcho(RDevUsbcClient& aUsb, TDes8& aData);
	TInt Run(TSession& aSession);
private:
	void HandleState();
	void HandleRequest();
	void EchoBulk();
	void ReadBulk();
	void ReadSetup();
private:
	RDevUsbcClient& iUsb;
	TDes8& iData;
	TSession* iSession;
	TBuf8<KSetupSize> iSetup;
	TBuf8<KControlBufferSize> iStored;
	TUint iState;
	TBool iIsReading;
	TBool iIsRemoved;
	TRequestStatus iStateStatus;
	TRequestStatus iSetupStatus;
	TRequestStatus iBulkStatus;
};

TEcho::TEcho(RDevUsbcClient& aUsb, TDes8& aData) : iUsb(aUsb), iData(aData) {
}

void TEcho::ReadBulk() {
	iIsReading = ETrue;
	iUsb.ReadUntilShort(iBulkStatus, KBulkOut, iData);
}

void TEcho::ReadSetup() {
	iUsb.Read(iSetupStatus, EEndpoint0, iSetup, KSetupSize);
}

void TEcho::HandleState() {
	iSession->iLastState = iState;
	if (iState == EUsbcDeviceStateConfigured) {
		++iSession->iConfigurations;
		if (!iIsReading)
			ReadBulk();
	}
	// The device also passes through the undefined state when it reconnects.
	iIsRemoved = iState == EUsbcDeviceStateUndefined && iSession->iConfigurations > 1;
	if (!iIsRemoved)
		iUsb.AlternateDeviceStatusNotify(iStateStatus, iState);
}

void TEcho::HandleRequest() {
	TInt length = iSetup[6] | (iSetup[7] << 8);
	TRequestStatus status;
	switch (iSetup[1]) {
		case ERequestStore:
			iStored.Zero();
			if (length) {
				iUsb.Read(status, EEndpoint0, iStored, length);
				User::WaitForRequest(status);
			}
			iUsb.SendEp0StatusPacket();
			break;
		case ERequestLoad:
			iUsb.Write(status, EEndpoint0, iStored, iStored.Length(), iStored.Length() < length);
			User::WaitForRequest(status);
			break;
		case ERequestCancel:
			iUsb.ReadCancel(KBulkOut);
			User::WaitForRequest(iBulkStatus);
			iSession->iCancelledRead = iBulkStatus.Int();
			iUsb.Write(status, KBulkIn, iSetup, iSetup.Length());
			iUsb.WriteCancel(KBulkIn);
			User::WaitForRequest(status);
			iSession->iCancelledWrite = status.Int();
			ReadBulk();
			iUsb.SendEp0StatusPacket();
			break;
		case ERequestReconnect:
			iUsb.SendEp0StatusPacket();
			iUsb.ReEnumerate(status);
			User::WaitForRequest(status);
			iSession->iReconnected = status.Int();
			break;
		default:
			iUsb.HaltEndpoint(EEndpoint0);
	}
}

void TEcho::EchoBulk() {
	iIsReading = EFalse;
	TInt r = iBulkStatus.Int();
	if (r != KErrNone) {
		iSession->iReadAfterRemoval = r;
		return;
	}
	TRequestStatus status;
	iUsb.Write(status, KBulkIn, iData, iData.Length(), ETrue);
	User::WaitForRequest(status);
	ReadBulk();
}

TInt TEcho::Run(TSession& aSession) {
	iSession = &aSession;
	RTimer timer;
	TInt r = timer.CreateLocal();
	if (r != KErrNone)
		return r;
	TRequestStatus expired;
	timer.After(expired, KSessionUs);
	iUsb.AlternateDeviceStatusNotify(iStateStatus, iState);
	ReadSetup();
	while (!iIsRemoved || iIsReading) {
		User::WaitForAnyRequest();
		if (expired != KRequestPending) {
			r = KErrTimedOut;
			break;
		}
		// A lost connection ends the read and then changes the state.
		if (iIsReading && iBulkStatus != KRequestPending) {
			EchoBulk();
		} else if (!iIsRemoved && iStateStatus != KRequestPending) {
			HandleState();
		} else if (iSetupStatus != KRequestPending) {
			if (iSetupStatus == KErrNone)
				HandleRequest();
			ReadSetup();
		}
	}
	iUsb.ReadCancel(EEndpoint0);
	User::WaitForRequest(iSetupStatus);
	if (!iIsRemoved) {
		iUsb.AlternateDeviceStatusNotifyCancel();
		User::WaitForRequest(iStateStatus);
	}
	if (iIsReading) {
		iUsb.ReadCancel(KBulkOut);
		User::WaitForRequest(iBulkStatus);
	}
	if (r != KErrTimedOut) {
		timer.Cancel();
		User::WaitForRequest(expired);
	}
	timer.Close();
	return r;
}

static TInt OpenInterface(RDevUsbcClient& aUsb) {
	TInt r = User::LoadLogicalDevice(_L("eusbc"));
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	r = aUsb.Open(0);
	if (r != KErrNone)
		return r;
	TUsbcInterfaceInfoBuf interface;
	interface().iClass = TUsbcClassInfo(KVendorClass, 0, 0);
	interface().iTotalEndpointsUsed = 2;
	interface().iEndpointData[0] = TUsbcEndpointInfo(KUsbEpTypeBulk, KUsbEpDirIn, KPacketSize);
	interface().iEndpointData[1] = TUsbcEndpointInfo(KUsbEpTypeBulk, KUsbEpDirOut, KPacketSize);
	r = aUsb.SetInterface(0, interface);
	if (r == KErrNone)
		r = aUsb.PowerUpUdc();
	if (r == KErrNone)
		r = aUsb.DeviceConnectToHost();
	return r;
}

// The USB cable takes the place of the data cable, so the results wait until the data cable is back.
static void TestExchange(RDevUsbcClient& aUsb, TDes8& aData) {
	TInt r = HostLink::Run("USB_EXCHANGE");
	Tap::Equal(r, KErrNone, "the host connects the USB cable");
	if (r != KErrNone)
		return;
	TSession session;
	Mem::FillZ(&session, sizeof(session));
	TEcho echo(aUsb, aData);
	r = echo.Run(session);
	User::After(KCableReturnUs);
	Tap::Equal(r, KErrNone, "the host removes the cable in time");
	if (r != KErrNone)
		return;
	Tap::Equal(session.iConfigurations, 2, "the host configures the phone again after it reconnects");
	Tap::Equal(session.iReconnected, KErrNone, "the phone reconnects");
	Tap::Equal(session.iCancelledRead, KErrCancel, "a read can be cancelled");
	Tap::Equal(session.iCancelledWrite, KErrCancel, "a write can be cancelled");
	Tap::Equal(session.iReadAfterRemoval, KErrUsbDeviceNotConfigured, "the removal of the cable ends a read");
	Tap::Equal(session.iLastState, EUsbcDeviceStateUndefined, "the removal of the cable is reported");
}

GLDEF_C TInt E32Main() {
	RDevUsbcClient usb;
	TInt r = OpenInterface(usb);
	Tap::Equal(r, KErrNone, "open a vendor interface");
	HBufC8* data = HBufC8::New(KBulkBufferSize);
	Tap::Check(data != NULL, "allocate the buffer");
	if (r == KErrNone && data) {
		if (HostLink::IsEmulator()) {
			TPtr8 buffer = data->Des();
			TestExchange(usb, buffer);
		} else {
			Tap::Skip("exchange", "only the emulator can change the cable");
		}
	}
	delete data;
	usb.Close();
	return Tap::Finish();
}
