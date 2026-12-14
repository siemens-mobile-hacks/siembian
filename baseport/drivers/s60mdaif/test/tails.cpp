#include <e32debug.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"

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
	_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	_LIT8(KSpeaker, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	if (aIsc.Exchange(KOpen, KOpened) != KErrNone || aIsc.Exchange(KSpeaker, KWritten) != KErrNone ||
		aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 1;
	TUint8* address = NULL;
	TMap map = { 0x10000000, 7680, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNone)
		return 2;
	TInt32* ring = reinterpret_cast<TInt32*>(address);

	_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStarted, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x00\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStopped, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x02\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x0f\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x0f\x00");

	TBuf8<24> write(KWrite);
	TBuf8<16> done(KDone);
	static const TInt16 KWave[] = { 0, 1060, 2048, 2896, 3547, 3956, 4096, 3956, 3547, 2896, 2048, 1060 };
	for (TInt trial = 0; trial <= 7; ++trial) {
		if (aIsc.Exchange(KStart, KStarted) != KErrNone)
			return 3;
		TInt blocks = (trial + 1) / 2;
		TInt full = trial ? 12 : 0;
		TInt writes = trial == 7 ? full : full + 1;
		for (TInt n = 0; n < writes; ++n) {
			TInt active = n < full ? 4 : blocks;
			for (TInt i = 0; i < 960; ++i) {
				TInt32* left = ring + (i / 240) * 480 + i % 240;
				if (trial == 7) {
					TInt high = n < 6 ? 0x7fff00 : 0x1000000;
					TInt low = n < 6 ? -0x800000 : -0x1000000;
					*left = ((i / 24) & 1) ? high : low;
					left[240] = ((i / 12) & 1) ? high : low;
					continue;
				}
				TInt sample = KWave[i % 12] * ((i / 12) & 1 ? -256 : 256);
				*left = trial ? 0 : KWave[(2 * i) % 12] * ((i / 6) & 1 ? -256 : 256);
				left[240] = i < active * 240 ? sample : 0;
			}
			TInt position = 0;
			if (!trial)
				position = 1920;
			else if (n == full && (trial & 1))
				position = blocks * 1920;
			write[14] = done[14] = position >> 8;
			write[15] = done[15] = position & 255;
			if (aIsc.Exchange(write, done) != KErrNone)
				return 4;
			Mem::Fill(address, 7680, 0x55);
		}
		if (trial)
			User::After(240000);
		if (aIsc.Exchange(KStop, KStopped) != KErrNone)
			return 5;
	}
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RMdaifTest driver;
	RIscTest isc;
	TInt r = Check(driver, isc);
	isc.Close();
	driver.Close();
	RDebug::Print(_L("PCM tails regression result %d"), r);
	return r;
}
