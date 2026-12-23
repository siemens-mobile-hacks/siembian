#include <e32debug.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"
#include "../../isi/equalizer.h"

static TInt Check(RMdaifTest& aDriver, RMdaifTest& aObserver, RIscTest& aIsc) {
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
	if (aIsc.Exchange(KBypass, KApplied) != KErrNone)
		return 14;
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\xf0\x01\x34\x00\x00\x00\x00");
	TBuf8<24> start(KStart);
	TBuf8<16> started(KStarted);
	TBuf8<24> stop(KStop);
	TBuf8<16> stopped(KStopped);
	start[18] = started[14] = 4;
	started[13] = 1;
	if (aIsc.Exchange(start, started) != KErrNone)
		return 15;
	started[13] = 0;
	for (TInt trial = 0; trial < 3; ++trial) {
		TBool rate44 = trial != 0;
		TBool hardware = trial == 1;
		start[18] = started[14] = stop[18] = stopped[14] = write[20] = rate44 ? 1 : 2;
		write[14] = done[14] = write[15] = done[15] = 0;
		static const TUint16 KExtreme[] = { 0x4080, 0x3e00, 0x3f80, 0x4080, 0x3e00 };
		effects[311] = 0xc0;
		if (rate44) {
			for (TInt i = 0; i < 5; ++i) {
				effects[310 + 24 * i] = KExtreme[i] >> 8;
				effects[311 + 24 * i] = KExtreme[i] & 255;
			}
		}
		TMdaifEqualizer reference;
		reference.Reset();
		if (!reference.Configure(effects.Ptr() + 10, effects.Length() - 10))
			return 28;
		static TUint16 stimulus[20 * 960 * 2];
		Mem::FillZ(stimulus, sizeof(stimulus));
		for (TInt i = 0; i < 20 * 960; ++i)
			stimulus[2 * i + 1] = KWave[i % 12] * ((i / 12) & 1 ? -1 : 1);
		stimulus[13 * 960 * 2 - 1] = 0x8000;
		if (!hardware)
			reference.Process(stimulus, 20 * 960 * 2, rate44);
		if (aIsc.Exchange(start, started) != KErrNone)
			return 27;
		if (hardware && aIsc.Exchange(effects, KApplied) != KErrNone)
			return 29;
		for (TInt n = 0; n < 20; ++n) {
			for (TInt i = 0; i < 960; ++i) {
				TInt32* left = ring + (i / 240) * 480 + i % 240;
				*left = 0;
				left[240] = TInt16(stimulus[2 * (n * 960 + i) + 1]) * 256;
			}
			if (aIsc.Exchange(write, done) != KErrNone)
				return 30;
		}
		User::After(240000);
		if (aIsc.Exchange(stop, stopped) != KErrNone)
			return 31;
	}
	TUint8* directory = NULL;
	TMap lookup = { 0x08000000, 80, &directory, 0 };
	if (aDriver.DoControl(2, &lookup) != KErrNone || !directory)
		return 22;
	const volatile TUint32& position = *reinterpret_cast<const volatile TUint32*>(directory + 12);
	TUint32 expected = position;
	directory = NULL;
	if (aObserver.Open() != KErrNone || aObserver.DoControl(2, &lookup) != KErrNone || !directory)
		return 23;
	const volatile TUint32& peer = *reinterpret_cast<const volatile TUint32*>(directory + 12);
	if (!expected || peer != expected)
		return 24;
	enum TTail { EFull, EShort, EPadded };
	for (TInt trial = 0; trial < 6; ++trial) {
		TInt rate = (trial & 1) ? 2 : 1;
		TInt tail = trial / 2;
		start[18] = started[14] = stop[18] = stopped[14] = rate;
		if (aIsc.Exchange(start, started) != KErrNone)
			return 16;
		write[14] = done[14] = 0;
		write[15] = done[15] = 0;
		write[20] = rate == 1 ? 2 : 1;
		if (aIsc.Exchange(write, KRejected) != KErrNone)
			return 17;
		write[20] = rate;
		write[15] = 1;
		if (aIsc.Exchange(write, KRejected) != KErrNone)
			return 20;
		write[15] = 0;
		for (TInt i = 0; i < 960; ++i) {
			TInt32* left = ring + (i / 240) * 480 + i % 240;
			*left = left[240] = KWave[i % 12] * ((i / 12) & 1 ? -256 : 256);
		}
		for (TInt n = 0; n < 12; ++n) {
			if (aIsc.Exchange(write, done) != KErrNone)
				return 18;
		}
		TUint32 progress = position - expected;
		if (!progress || progress >= 240)
			return 25;
		if (tail != EFull) {
			if (tail == EShort) {
				write[14] = done[14] = 0x07;
				write[15] = done[15] = 0x80;
			} else {
				Mem::FillZ(address + 1920, 7680 - 1920);
			}
			if (aIsc.Exchange(write, done) != KErrNone)
				return 21;
		}
		Mem::Fill(address, 7680, 0x55);
		User::After(240000);
		if (aIsc.Exchange(stop, stopped) != KErrNone)
			return 19;
		expected += 240;
		if (tail != EFull)
			expected += tail == EShort ? 5 : 20;
		if (position != expected || peer != expected)
			return 26;
	}
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RMdaifTest driver;
	RIscTest isc;
	RMdaifTest observer;
	TInt r = Check(driver, observer, isc);
	observer.Close();
	isc.Close();
	driver.Close();
	RDebug::Print(_L("PCM tails regression result %d"), r);
	return r;
}
