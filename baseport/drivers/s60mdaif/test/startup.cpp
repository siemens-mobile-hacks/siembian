#include <e32debug.h>
#include "../../isi/test/isc.h"

class RMdaifTest : public RBusLogicalChannel {
public:
	using RBusLogicalChannel::DoControl;
	using RBusLogicalChannel::DoRequest;

	TInt Open(TInt aMajor = 1) {
		_LIT(KName, "MdaifDriver");
		return DoCreate(KName, TVersion(aMajor, 0, 1), KNullUnit, NULL, NULL, EOwnerProcess);
	}
};

struct TMap {
	TUint32 iAddress;
	TUint32 iSize;
	TUint8** iResult;
	TUint32 iWritable;
};

static TInt Check(RMdaifTest& aDriver, RIscTest& aIsc) {
	_LIT(KFile, "AAMdaifDriver.ldd");
	TInt r = User::LoadLogicalDevice(KFile);
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	if (aDriver.Open(2) != KErrNotSupported)
		return 1;
	r = aDriver.Open();
	if (r != KErrNone)
		return r;
	r = aIsc.Open(37);
	if (r != KErrNone)
		return r;

	_LIT8(KRequest, "\x00\x00\x6c\xf3\x0a\x00\x00\x25\x09\x30\x00\x00\x00\x00\x00\x00");
	_LIT8(KReply, "\x00\x6c\x00\xf3\x26\x00\x25\x00\x09\x31\x00\x00"
		"\x00\x00\x00\x00\x00\x00\x10\x00\x00\x00\x20\x00\x00\x00\x30\x00"
		"\x00\x00\x10\x00\x00\x00\x10\x00\x00\x00\x10\x00\x00\x00\x10\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x09\xf0\x01\x30\x00\x00\x00\x00");
	if (aIsc.Exchange(KRequest().Left(10), KRejected) != KErrNone)
		return 2;
	if (aIsc.Exchange(KRequest, KReply) != KErrNone)
		return 3;

	TUint8* buffers[4];
	for (TInt i = 0; i < 4; ++i) {
		TMap map = { 0x10000000u + i * 4096u, 4096, &buffers[i], 1 };
		if (aDriver.DoControl(2, &map) != KErrNone)
			return 4;
		buffers[i][0] = i + 1;
		buffers[i][4095] = i + 5;
	}
	for (TInt i = 0; i < 4; ++i) {
		if (buffers[i][0] != i + 1 || buffers[i][4095] != i + 5)
			return 5;
	}
	TUint8* address = NULL;
	TMap map = { 0x10004000, 4096, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNotSupported || address)
		return 6;
	map.iAddress = 0x10000000;
	map.iSize = 4097;
	if (aDriver.DoControl(2, &map) != KErrArgument || address)
		return 7;
	map.iSize = 4096;
	map.iResult = NULL;
	if (aDriver.DoControl(2, &map) != KErrBadDescriptor)
		return 8;
	map.iResult = &address;
	if (aDriver.DoControl(2, &map) != KErrNone || address != buffers[0])
		return 9;

	TRequestStatus request;
	aDriver.DoRequest(0, request);
	aDriver.Close();
	User::WaitForRequest(request);
	if (request != KErrNotSupported)
		return 10;
	r = aDriver.Open();
	if (r != KErrNone)
		return r;
	if (aDriver.DoControl(2, &map) != KErrNone || address[0] || address[4095])
		return 11;

	TRequestStatus receive = KRequestPending;
	TBuf8<64> reply;
	TPckgBuf<TUint16> needed;
	TAny* args[] = { &receive, &reply, &needed };
	r = aIsc.DoControl(4, args);
	if (r != KErrNone)
		return r;
	aDriver.Close();
	aIsc.Close();
	User::WaitForRequest(receive);
	return receive == KErrCancel ? KErrNone : 12;
}

GLDEF_C TInt E32Main() {
	RMdaifTest driver;
	RIscTest isc;
	TInt r = Check(driver, isc);
	isc.Close();
	driver.Close();
	RDebug::Print(_L("Mdaif startup regression result %d"), r);
	return r;
}
