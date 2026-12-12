#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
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

static TInt CheckPlayback(RIscTest& aIsc) {
	_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStarted, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x00\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStopped, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x02\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x0f\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x0f\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\xf0\x01\x34\x00\x00\x00\x00");

	if (aIsc.Exchange(KStart, KStarted) != KErrNone)
		return 16;
	TInt period;
	TInt r = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL);
	if (r != KErrNone)
		return r;
	TUint32 sent = User::NTickCount();
	if (aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 17;
	if ((User::NTickCount() - sent) * period < 20000)
		return 18;
	TBuf8<24> wrap(KWrite);
	wrap[14] = 0x0E;
	TBuf8<16> done(KDone);
	done[14] = 0x0E;
	if (aIsc.Exchange(wrap, done) != KErrNone)
		return 19;
	wrap[14] = 0x10;
	if (aIsc.Exchange(wrap, KRejected) != KErrNone)
		return 20;

	wrap[14] = 0x0D;
	const TDesC8* frame = &wrap;
	if (aIsc.DoControl(17, &frame) != KErrNone || aIsc.Exchange(KStop, KStopped) != KErrNone)
		return 21;
	User::After(40000);
	if (aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 22;
	return KErrNone;
}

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

	TUint8* directory = NULL;
	TMap lookup = { 0x08000000, 80, &directory, 0 };
	if (aDriver.DoControl(2, &lookup) != KErrNone || !directory || directory[4] || directory[5])
		return 13;
	lookup.iWritable = 1;
	if (aDriver.DoControl(2, &lookup) != KErrNotSupported)
		return 14;
	lookup.iWritable = 0;
	lookup.iSize = 81;
	if (aDriver.DoControl(2, &lookup) != KErrArgument)
		return 15;
	r = CheckPlayback(aIsc);
	if (r != KErrNone)
		return r;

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
