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
	_LIT8(KEffects, "\x00\x00\x6c\xf3\xba\x01\x00\x25\x04\x51\x00\x00\x00\x03\x00\x02\x00\x32\x01\x94");
	_LIT8(KApplied, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x04\x52\x00\x00");
	_LIT8(KBypass, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x04\x51\x00\x00\x00\x03\x00\x00\x00\x00\x00\x00");
	TBuf8<448> effects(KEffects);
	effects.AppendFill(0, effects.MaxLength() - effects.Length());
	for (TInt band = 0; band < 5; ++band) {
		effects[310 + 24 * band] = 0x3f;
		effects[311 + 24 * band] = (band & 1) ? 0x40 : 0xc0;
	}
	effects[421] = 0x33;
	effects[423] = 0x44;
	for (TInt trial = 0; trial < 3; ++trial) {
		// 1.4921875 is outside the DSP gain grid.
		if (trial == 2)
			effects[311] = 0xbf;
		if (aIsc.Exchange(KStart, KStarted) != KErrNone)
			return 6;
		if (aIsc.Exchange(effects, KApplied) != KErrNone)
			return 7;
		for (TInt n = 0; n < 45; ++n) {
			if (n == 6 && aIsc.Exchange(effects, KApplied) != KErrNone)
				return 11;
			if (n == 17 && trial != 2) {
				for (TInt band = 0; band < 5; ++band)
					effects[311 + 24 * band] = (band & 1) ? 0xc0 : 0x40;
				if (aIsc.Exchange(effects, KApplied) != KErrNone)
					return 12;
				for (TInt band = 0; band < 5; ++band)
					effects[311 + 24 * band] = (band & 1) ? 0x40 : 0xc0;
			}
			if (n == 30 && aIsc.Exchange(KBypass, KApplied) != KErrNone)
				return 8;
			if (n == 38 && aIsc.Exchange(effects, KApplied) != KErrNone)
				return 13;
			for (TInt i = 0; i < 960; ++i) {
				TInt32* left = ring + (i / 240) * 480 + i % 240;
				TInt sample = KWave[i % 12] * ((i / 12) & 1 ? -256 : 256);
				*left = trial ? sample : 0;
				left[240] = trial ? 0 : sample;
			}
			if (trial == 0 && n == 12)
				ring[1919] = -0x800000;
			if (aIsc.Exchange(write, done) != KErrNone)
				return 9;
		}
		User::After(240000);
		if (aIsc.Exchange(KStop, KStopped) != KErrNone)
			return 10;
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
