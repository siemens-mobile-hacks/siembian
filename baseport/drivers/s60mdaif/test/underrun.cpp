#include <e32debug.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"

_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
	"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");

static TInt CheckReceiver(RMdaifTest& aDriver, RIscTest& aIsc) {
	_LIT8(KRoute, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x01\x3f\x00\x04\x00\x01\x00\x0a\x00\xff\x00\x00");
	_LIT8(KClear, "\x00\x00\x6c\xf3\x0a\x00\x00\x25\x01\x3f\x00\xff\x00\x00\x00\x00");
	_LIT8(KRouted, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x01\x40\x00\x00");
	_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x02\x00\x02\x00\x00\x00\x00\x00\x02\x00\x02\x00\x00");
	_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x02\x00\x01\x00\x00\x00\x00\x00\x02\x00\x02\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x02\x33\x00\x02\x00\x00\x00\x02");
	_LIT8(KGain, "\x00\x00\x6c\xf3\x1e\x00\x00\x25\x03\x41\x00\x00\x00\x00\x00\x00\x00\x02\x00\x0a\x40\x00\x00\x01"
		"\x00\x40\x00\x00\x00\x02\x00\x00\x00\x00\x00\x00");
	_LIT8(KApplied, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x03\x42\x00\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x04\x34\x00\x02\x00\x00\x00\x00\x00\x01\x00\x00\x00\x02\x00\x00");
	_LIT8(KPlayed, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x04\x35\x00\x02\x00\x00\x00\x00");
	_LIT8(KVolume, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x01\x00\x00\x00\x01\x03\x08\x00\x00\x00\x09\x00\x00"
		"\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	TUint8* address = NULL;
	TMap map = { 0x10003c00, 640, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNone)
		return 29;
	static const TInt16 KTone[] = { 0, 1567, 2896, 3784, 4096, 3784, 2896, 1567 };
	TInt16* ring = reinterpret_cast<TInt16*>(address);
	if (aIsc.Exchange(KRoute, KRouted) != KErrNone || aIsc.Exchange(KStart, KDone) != KErrNone)
		return 30;
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x24\x00\x01\xf0\x01\x3f\x00\x00\x00\x00");
	RIscTest other;
	TInt r = other.Open(36);
	if (r == KErrNone)
		r = other.Exchange(KRoute, KRejected);
	TBuf8<16> gainRejected(KRejected);
	gainRejected[8] = 3;
	gainRejected[11] = 0x41;
	if (r == KErrNone)
		r = other.Exchange(KGain, gainRejected);
	other.Close();
	if (r != KErrNone)
		return 34;
	if (aIsc.Exchange(KGain, KApplied) != KErrNone || aIsc.Exchange(KVolume, KWritten) != KErrNone ||
		aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 31;
	for (TInt pass = 0; pass < 2; ++pass) {
		for (TInt i = 0; i < 320; ++i) {
			TInt phase = i * (pass + 1);
			ring[i] = KTone[phase % 8] * ((phase / 8) & 1 ? -1 : 1);
		}
		for (TInt i = 0; i < 12; ++i) {
			if (aIsc.Exchange(KWrite, KPlayed) != KErrNone)
				return 32;
		}
		if (!pass)
			User::After(300000);
	}
	if (aIsc.Exchange(KStop, KDone) != KErrNone || aIsc.Exchange(KClear, KRouted) != KErrNone)
		return 33;
	return KErrNone;
}

static void FillSpeaker(TInt32* aRing, TInt aKHz) {
	static const TInt16 KWave[] = {
		0, 535, 1060, 1567, 2048, 2493, 2896, 3250, 3547, 3784, 3956, 4061,
		4096, 4061, 3956, 3784, 3547, 3250, 2896, 2493, 2048, 1567, 1060, 535
	};
	for (TInt i = 0; i < 1920; ++i) {
		TInt phase = i * aKHz;
		aRing[i] = KWave[phase % 24] * ((phase / 24) & 1 ? -256 : 256);
	}
}

static TInt Check(RMdaifTest& aDriver, RIscTest& aIsc) {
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
	_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
	_LIT8(KOpened, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x01\x01\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	_LIT8(KSpeaker, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	if (aIsc.Exchange(KOpen, KOpened) != KErrNone || aIsc.Exchange(KSpeaker, KWritten) != KErrNone ||
		aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 1;
	_LIT8(KStream, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KReply, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x00\x00");
	TBuf8<24> stream(KStream);
	TUint8* address = NULL;
	TMap map = { 0x10000000, 7680, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNone)
		return 2;
	TInt32* ring = reinterpret_cast<TInt32*>(address);
	FillSpeaker(ring, 1);
	if (aIsc.Exchange(stream, KReply) != KErrNone)
		return 3;
	for (TInt block = 0; block < 68; ++block) {
		if (block == 20 || block == 44) {
			User::After(400000);
			FillSpeaker(ring, block == 20 ? 2 : 4);
		}
		if (aIsc.Exchange(KWrite, KDone) != KErrNone)
			return 4;
	}
	User::After(240000);
	FillSpeaker(ring, 3);
	TBuf8<24> write(KWrite);
	TBuf8<16> done(KDone);
	write[14] = done[14] = 0x07;
	write[15] = done[15] = 0x80;
	if (aIsc.Exchange(write, done) != KErrNone)
		return 6;
	Mem::FillZ(ring, 7680);
	User::After(140000);
	stream[13] = 1;
	if (aIsc.Exchange(stream, KReply) != KErrNone)
		return 5;
	return CheckReceiver(aDriver, aIsc);
}

GLDEF_C TInt E32Main() {
	RMdaifTest driver;
	RIscTest isc;
	TInt r = Check(driver, isc);
	isc.Close();
	driver.Close();
	RDebug::Print(_L("PCM underrun regression result %d"), r);
	return r;
}
