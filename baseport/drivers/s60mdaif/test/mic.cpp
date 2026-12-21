#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"

static TInt Record(RMdaifTest& aDriver, RIscTest& aIsc, RIscTest& aOther) {
	_LIT(KFile, "AAMdaifDriver.ldd");
	TInt r = User::LoadLogicalDevice(KFile);
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	r = aDriver.Open();
	if (r != KErrNone)
		return r;
	r = aIsc.Open(37);
	if (r != KErrNone)
		return r;
	TUint8* ring = NULL;
	TMap map = { 0x10005a00, 7680, &ring, 1 };
	r = aDriver.DoControl(2, &map);
	if (r != KErrNone)
		return r;
	_LIT8(KRoute, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x01\x3f\x00\x12\x00\x01\x00\x05\x00\xff\x00\x00");
	_LIT8(KRouted, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x01\x40\x00\x00");
	_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x03\x00\x02\x00\x00\x00\x00\x00\x02\x00\x02\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x03\x00\x00\x00\x02");
	_LIT8(KRead, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x00\x36\x00\x03\x00\x00\x00\x00\x00\x01\x00\x00");
	_LIT8(KReady, "\x00\x6c\x00\xf3\x0e\x00\x25\x00\x00\x37\x00\x03\x00\x00\x00\x00\x00\x00\x00\x02");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x00\xf0\x01\x36\x00\x00\x00\x00");
	TInt period;
	r = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL);
	if (r != KErrNone)
		return r;
	if (aIsc.Exchange(KRoute, KRouted) != KErrNone)
		return 1;
	TBuf8<24> stop(KStart);
	stop[13] = 1;
	if (aIsc.Exchange(KStart, KDone) != KErrNone || aIsc.Send(KRead) != KErrNone || aIsc.Send(stop) != KErrNone)
		return 6;
	if (aIsc.Receive(KRejected) != KErrNone || aIsc.Receive(KDone) != KErrNone)
		return 7;
	r = aOther.Open(36);
	if (r != KErrNone)
		return r;
	_LIT8(KForeignRead, "\x00\x6c\x00\xf3\x0a\x00\x24\x00\x00\xf0\x01\x36\x00\x00\x00\x00");
	_LIT8(KForeignStop, "\x00\x6c\x00\xf3\x0a\x00\x24\x00\x01\x33\x00\x03\x00\x01\x00\x02");
	for (TInt pass = 0; pass < 2; ++pass) {
		if (aIsc.Exchange(KStart, KDone) != KErrNone)
			return 2;
		RDebug::Print(_L("Mic started"));
		TUint32 start = User::NTickCount();
		if (aOther.Exchange(KRead, KForeignRead) != KErrNone || aOther.Exchange(stop, KForeignStop) != KErrNone)
			return 10;
		for (TInt block = 0; block < 5; ++block) {
			TBuf8<20> read(KRead);
			TBuf8<20> ready(KReady);
			read[14] = (block % 3) * 10;
			ready[14] = ((block + 1) % 3) * 10;
			if (aIsc.Exchange(read, ready) != KErrNone)
				return 3;
			const TInt16* samples = reinterpret_cast<const TInt16*>(ring + (block % 3) * 2560);
			TInt mean = 0;
			for (TInt i = 320; i < 1280; ++i)
				mean += samples[i];
			mean /= 960;
			TInt rising = 0;
			TInt peak = 0;
			for (TInt i = 320; i < 1280; ++i) {
				if (samples[i - 1] < mean && samples[i] >= mean)
					++rising;
				peak = Max(peak, Abs(samples[i] - mean));
			}
			RDebug::Print(_L("Mic peak %d periods %d"), peak, rising);
			TInt expected = pass ? 60 : 120;
			if (block && (Abs(rising - expected) > 2 || peak < 40 || peak >= 32767))
				return 4;
		}
		TUint32 elapsed = (User::NTickCount() - start) * period;
		RDebug::Print(_L("Mic five blocks in %d us"), elapsed);
		if (elapsed < 740000 || elapsed > 880000)
			return 8;
		if (aIsc.Exchange(KRead, KRejected) != KErrNone)
			return 9;
		if (aIsc.Exchange(stop, KDone) != KErrNone)
			return 5;
	}
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RMdaifTest driver;
	RIscTest isc;
	RIscTest other;
	TInt r = Record(driver, isc, other);
	other.Close();
	isc.Close();
	driver.Close();
	RDebug::Print(_L("Microphone regression result %d"), r);
	return r;
}
