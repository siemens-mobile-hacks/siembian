#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"

_LIT8(KInserted, "\x00\x6c\x00\x1c\x0a\x00\x24\x00\x00\x2f\x01\x01\x00\x00\x00\x00");
_LIT8(KRemoved, "\x00\x6c\x00\x1c\x0a\x00\x24\x00\x00\x2f\xff\xff\x00\x00\x00\x00");

static TInt RecordAmr(RIscTest& aIsc, RIscTest& aOther, TInt aPeriod) {
	_LIT8(KConfig, "\x00\x00\x6c\xe8\x0e\x00\x00\x24\x00\x19\x00\x02\x00\x0a\x00\x00\x00\x00\x00\x00");
	_LIT8(KConfigured, "\x00\x6c\x00\xe8\x06\x00\x24\x00\x00\x1a\x00\x00");
	_LIT8(KStart, "\x00\x00\x6c\xe8\x0a\x00\x00\x28\x00\x1c\x00\x03\x00\x00\x00\x00");
	_LIT8(KStop, "\x00\x00\x6c\xe8\x0a\x00\x00\x28\x00\x1e\x00\x00\x00\x00\x00\x00");
	_LIT8(KStopped, "\x00\x6c\x00\xe8\x06\x00\x28\x00\x00\x1f\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xe8\x0a\x00\x24\x00\x00\xf0\x01\x1e\x00\x00\x00\x00");
	_LIT8(KData, "\x00\x6c\x00\xe8\x2e\x00\x28\x00\x00\x1d\x00\x00\x00\x00\x00\x01\x00");
	static const TInt KBytes[] = { 13, 14, 16, 18, 20, 21, 27, 32 };
	if (aOther.Exchange(KConfig, KConfigured) != KErrNone)
		return 17;
	TBuf8<16> abandoned(KStart);
	abandoned[11] = 10;
	if (aIsc.Send(abandoned) != KErrNone)
		return 23;
	aIsc.Close();
	if (aIsc.Open(40) != KErrNone)
		return 24;
	if (aIsc.Send(KStart) != KErrNone)
		return 18;
	TBuf8<64> queued;
	if (aIsc.ReceiveFrame(queued) != KErrNone || queued.Left(KData().Length()) != KData || queued[17] != 4)
		return 19;
	User::After(300000);
	for (TInt i = 0; i < 8; ++i) {
		if (aIsc.ReceiveFrame(queued) != KErrNone || queued.Left(KData().Length()) != KData)
			return 21;
	}
	if (aIsc.Receive(KStopped) != KErrNone)
		return 22;
	if (aIsc.Exchange(KStop, KStopped) != KErrNone)
		return 20;
	for (TInt mode = 0; mode < 8; ++mode) {
		if (mode == 4) {
			RDebug::Print(_L("Mic stereo"));
			if (aOther.Receive(KInserted) != KErrNone)
				return 55;
		}
		TBuf8<16> start(KStart);
		start[11] += mode;
		if (aIsc.Send(start) != KErrNone)
			return 11;
		TBuf8<64> reply;
		TUint32 sent = 0;
		TBuf8<1024> frames;
		for (TInt i = 0; i < 32; ++i) {
			if (aIsc.ReceiveFrame(reply) != KErrNone || reply.Left(KData().Length()) != KData)
				return 12;
			if (!i) {
				sent = User::NTickCount();
				RDebug::Print(_L("Mic started AMR %d header %x"), mode, reply[17]);
				if (aOther.Exchange(KStop, KRejected) != KErrNone)
					return 13;
			}
			if (reply[17] != ((mode << 3) | 4))
				return 14;
			frames.Append(reply.Mid(17, KBytes[mode]));
		}
		TUint32 elapsed = (User::NTickCount() - sent) * aPeriod;
		if (aIsc.Exchange(KStop, KStopped) != KErrNone)
			return 15;
		RDebug::Print(_L("AMR mode %d in %d us"), mode, elapsed);
		if (elapsed < 590000 || elapsed > 650000)
			return 16;
		for (TInt offset = 0; offset < frames.Length(); offset += KBytes[mode]) {
			TBuf<64> hex;
			for (TInt j = 0; j < KBytes[mode]; ++j)
				hex.AppendNumFixedWidth(frames[offset + j], EHex, 2);
			RDebug::Print(_L("AMR %d %S"), mode, &hex);
		}
	}
	return KErrNone;
}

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
	TBuf8<20> pcmRoute(KRoute);
	pcmRoute[11] = 11;
	if (aIsc.Exchange(pcmRoute, KRouted) != KErrNone || aIsc.Exchange(KStart, KDone) != KErrNone)
		return 41;
	TBuf8<20> input(KRead);
	input[17] = 12;
	TBuf8<20> filled(KReady);
	filled[6] = 36;
	filled[14] = 10;
	if (aOther.Exchange(input, filled) != KErrNone)
		return 42;
	input[14] = 10;
	if (aIsc.Exchange(input, KRejected) != KErrNone || aOther.Exchange(stop, KForeignStop) != KErrNone)
		return 43;
	if (aOther.Send(input) != KErrNone || aIsc.Exchange(stop, KDone) != KErrNone)
		return 44;
	if (aIsc.Exchange(KStart, KDone) != KErrNone)
		return 46;
	input[14] = 30;
	if (aOther.Exchange(input, KForeignRead) != KErrNone)
		return 47;
	input[14] = 11;
	if (aOther.Exchange(input, KForeignRead) != KErrNone)
		return 48;
	input[14] = 10;
	filled[14] = 20;
	if (aOther.Exchange(input, filled) != KErrNone)
		return 49;
	if (aOther.Exchange(input, KForeignRead) != KErrNone || aIsc.Exchange(stop, KDone) != KErrNone)
		return 50;
	TBuf8<12> routed(KRouted);
	routed[6] = 36;
	if (aOther.Exchange(KRoute, routed) != KErrNone)
		return 45;
	_LIT8(KEvents, "\x1c\x2f");
	if (aOther.Subscribe(KEvents) != KErrNone)
		return 51;
	for (TInt pass = 0; pass < 2; ++pass) {
		if (pass && aIsc.Exchange(pcmRoute, KRouted) != KErrNone)
			return 54;
		RIscTest& reader = pass ? aOther : aIsc;
		if (aIsc.Exchange(KStart, KDone) != KErrNone)
			return 2;
		RDebug::Print(_L("Mic started"));
		TUint32 start = User::NTickCount();
		if (!pass && aOther.Exchange(KRead, KForeignRead) != KErrNone)
			return 10;
		if (aOther.Exchange(stop, KForeignStop) != KErrNone)
			return 55;
		if (!pass)
			RDebug::Print(_L("Mic mono"));
		for (TInt block = 0; block < 5; ++block) {
			TBuf8<20> read(KRead);
			TBuf8<20> ready(KReady);
			read[14] = (block % 3) * 10;
			ready[14] = ((block + 1) % 3) * 10;
			if (pass)
				ready[6] = 36;
			if (reader.Exchange(read, ready) != KErrNone)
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
		if (!pass && aOther.Receive(KInserted) != KErrNone)
			return 52;
		if (pass) {
			input[14] = 20;
			if (reader.Send(input) != KErrNone)
				return 56;
			RDebug::Print(_L("Mic unplug"));
			if (reader.Receive(KForeignRead) != KErrNone || aOther.Receive(KRemoved) != KErrNone)
				return 53;
			if (reader.Exchange(input, KForeignRead) != KErrNone)
				return 57;
		} else if (aIsc.Exchange(stop, KDone) != KErrNone) {
			return 5;
		}
	}
	if (aOther.Exchange(KRoute, routed) != KErrNone)
		return 58;
	aIsc.Close();
	r = aIsc.Open(40);
	if (r != KErrNone)
		return r;
	return RecordAmr(aIsc, aOther, period);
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
