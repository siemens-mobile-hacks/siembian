#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"

static TInt CheckRate(RIscTest& aIsc, const TDesC8& aWrite, const TDesC8& aDone, TInt aDurationMs, TInt aPeriod) {
	TBuf8<24> wrap(aWrite);
	TBuf8<16> done(aDone);
	TUint32 sent = 0;
	for (TInt i = 0; i < 24 + 360 / aDurationMs; ++i) {
		if (i == 24)
			sent = User::NTickCount();
		TInt position = ((i + 1) * aDurationMs * 384) % 7680;
		wrap[14] = position >> 8;
		done[14] = wrap[14];
		wrap[15] = position & 0xff;
		done[15] = wrap[15];
		if (aIsc.Exchange(wrap, done) != KErrNone)
			return 17;
	}
	TUint32 elapsed = (User::NTickCount() - sent) * aPeriod;
	RDebug::Print(_L("Mdaif %d ms blocks in %d us"), aDurationMs, elapsed);
	if (elapsed < 340000 || elapsed > 390000)
		return 18;
	return KErrNone;
}

static TInt OpenAudio(RIscTest& aIsc) {
	_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
	_LIT8(KOpened, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x01\x01\x00");
	return aIsc.Exchange(KOpen, KOpened);
}

_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");

static TInt SetVolume(RIscTest& aIsc, TInt aLevel) {
	_LIT8(KVolume, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	TBuf8<28> volume(KVolume);
	volume[21] = aLevel;
	return aIsc.Exchange(volume, KWritten);
}

_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
	"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");

static TInt CheckReceiver(RMdaifTest& aDriver, RIscTest& aIsc, TInt aPeriod) {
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

	TUint8* address = NULL;
	TMap map = { 0x10003c00, 640, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNone)
		return 29;
	static const TInt16 KTone[] = { 0, 1567, 2896, 3784, 4096, 3784, 2896, 1567 };
	TInt16* ring = reinterpret_cast<TInt16*>(address);
	for (TInt i = 0; i < 320; ++i)
		ring[i] = KTone[i % 8] * ((i / 8) & 1 ? -1 : 1);

	if (aIsc.Exchange(KRoute, KRouted) != KErrNone || aIsc.Exchange(KStart, KDone) != KErrNone)
		return 30;
	if (aIsc.Exchange(KGain, KApplied) != KErrNone || aIsc.Exchange(KVolume, KWritten) != KErrNone)
		return 31;
	if (aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 36;
	RDebug::Print(_L("Receiver insert"));
	TUint32 sent = 0;
	for (TInt i = 0; i < 24; ++i) {
		if (i == 12) {
			TBuf8<28> quieter(KVolume);
			quieter[21] = 3;
			if (aIsc.Exchange(quieter, KWritten) != KErrNone)
				return 32;
			sent = User::NTickCount();
		}
		if (aIsc.Exchange(KWrite, KPlayed) != KErrNone)
			return 33;
	}
	TUint32 elapsed = (User::NTickCount() - sent) * aPeriod;
	RDebug::Print(_L("Receiver remove"));
	RDebug::Print(_L("Mdaif 480 ms mono in %d us"), elapsed);
	if (elapsed < 460000 || elapsed > 500000)
		return 34;
	for (TInt i = 0; i < 6; ++i) {
		if (aIsc.Exchange(KWrite, KPlayed) != KErrNone)
			return 33;
	}
	TBuf8<24> write(KWrite);
	TBuf8<16> played(KPlayed);
	sent = User::NTickCount();
	for (TInt i = 0; i < 20; ++i) {
		TInt16* half = ring + (i & 1) * 160;
		for (TInt j = 0; j < 160; ++j) {
			TInt phase = (i & 1) ? j : j * 2;
			half[j] = KTone[phase % 8] * ((phase / 8) & 1 ? -1 : 1);
		}
		write[14] = played[14] = (i & 1) ? 0 : 1;
		write[15] = played[15] = (i & 1) ? 0 : 0x40;
		if (aIsc.Exchange(write, played) != KErrNone)
			return 59;
		Mem::FillZ(half, 320);
	}
	elapsed = (User::NTickCount() - sent) * aPeriod;
	RDebug::Print(_L("Mdaif alternating mono halves in %d us"), elapsed);
	if (elapsed < 380000 || elapsed > 420000)
		return 60;
	for (TInt i = 0; i < 320; ++i)
		ring[i] = KTone[i % 8] * ((i / 8) & 1 ? -1 : 1);
	RDebug::Print(_L("Receiver reinsert"));
	_LIT8(KMute, "\x00\x00\x6c\xf3\x1e\x00\x00\x25\x03\x41\x00\x00\x00\x00\x00\x00\x00\x15\x00\x0a\x70\x00\xff\xf4"
		"\x00\x70\x00\x00\xff\xf4\x00\x00\x00\x00\x00\x00");
	TBuf8<28> lowest(KVolume);
	lowest[21] = 0;
	TBuf8<28> disable(KEnable);
	disable[21] = 0;
	if (aIsc.Exchange(lowest, KWritten) != KErrNone)
		return 37;
	for (TInt i = 0; i < 36; ++i) {
		if (i == 12 && (aIsc.Exchange(disable, KWritten) != KErrNone || aIsc.Exchange(KMute, KApplied) != KErrNone))
			return 38;
		if (i == 24 && (aIsc.Exchange(KGain, KApplied) != KErrNone || aIsc.Exchange(KEnable, KWritten) != KErrNone))
			return 39;
		if (aIsc.Exchange(KWrite, KPlayed) != KErrNone)
			return 40;
	}
	if (aIsc.Send(KWrite) != KErrNone || aIsc.Exchange(KStop, KDone) != KErrNone)
		return 61;
	sent = User::NTickCount();
	if (aIsc.Send(KStart) != KErrNone)
		return 62;
	RDebug::Print(_L("Receiver reopening"));
	if (aIsc.Receive(KDone) != KErrNone)
		return 62;
	RDebug::Print(_L("Receiver reopened in %u us"), (User::NTickCount() - sent) * aPeriod);
	if (aIsc.Exchange(KWrite, KPlayed) != KErrNone)
		return 62;
	if (aIsc.Exchange(KStop, KDone) != KErrNone || aIsc.Exchange(KClear, KRouted) != KErrNone)
		return 35;
	return KErrNone;
}

enum TEqProfile { EBoost, ECut, EAlternating };

static TInt CheckEffects(RIscTest& aIsc, TEqProfile aProfile) {
	_LIT8(KHeader, "\x00\x00\x6c\xf3\xba\x01\x00\x25\x04\x51\x00\x00\x00\x03\x00\x02\x00\x32\x01\x94");
	_LIT8(KApplied, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x04\x52\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x04\xf0\x01\x51\x00\x00\x00\x00");
	TBuf8<448> effects(KHeader);
	effects.AppendFill(0, effects.MaxLength() - effects.Length());
	for (TInt band = 0; band < 5; ++band) {
		effects[310 + 24 * band] = 0x3f;
		effects[311 + 24 * band] = 0x80;
	}
	if (aProfile == EBoost) {
		effects[358] = 0x40;
		effects[359] = 0;
	}
#ifdef AUDIO_CONTROL
	else if (aProfile == ECut) {
		// Install the same JTAB chain with one Q12 step above unity at 60 Hz.
		effects[312] = 0x08;
	}
#else
	else if (aProfile == ECut) {
		effects[358] = 0x3e;
		effects[359] = 0;
	} else {
		for (TInt band = 0; band < 5; ++band)
			effects[311 + 24 * band] = band & 1 ? 0xc0 : 0;
	}
#endif
	effects[420] = 0;
	effects[421] = 0x33;
	effects[423] = 0x44;
	if (aIsc.Exchange(effects, KApplied) != KErrNone)
		return 26;
	effects[358] = 0x7f;
	effects[359] = 0x80;
	return aIsc.Exchange(effects, KRejected);
}

_LIT8(KPlaying, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x02\x00\x00");
_LIT8(KStopTone, "\x00\x00\x6c\x77\x06\x00\x00\x25\x01\x07\x00\x00");
_LIT8(KToneStopped, "\x00\x6c\x00\x77\x06\x00\x25\x00\x01\x08\x00\x00");
_LIT8(KEnded, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x09\x00\x00");
_LIT8(KDigit, "\x00\x00\x6c\x77\x32\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
	"\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
	"\x01\x00\x00\x14\x00\x0c\x01\x00\x11\x01\x0f\x04\x31\x00\x04\x00\x64\x10\x0b\x00\x00\x00\x00\x00");

static TInt CheckCaptureSlots(RMdaifTest& aDriver, RIscTest& aIsc) {
	_LIT8(KStream, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KReply, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\xf0\x01\x34\x00\x00\x00\x00");
	for (TInt slot = 1; slot <= 3; slot += 2) {
		TUint8* address = NULL;
		TMap map = { 0x10000000u + slot * 7680u, 7680, &address, 1 };
		if (aDriver.DoControl(2, &map) != KErrNone)
			return 64;
		TBuf8<24> stream(KStream);
		TBuf8<16> reply(KReply);
		TBuf8<24> write(KWrite);
		stream[11] = reply[11] = write[11] = slot;
		reply[13] = 1;
		if (aIsc.Exchange(stream, reply) != KErrNone)
			return 65;
		if (aIsc.Exchange(write, KRejected) != KErrNone)
			return 66;
		stream[15] = stream[17] = 0;
		if (slot == 3) {
			stream[18] = reply[14] = 0;
			stream[19] = reply[15] = 2;
		}
		if (aIsc.Exchange(stream, reply) != KErrNone)
			return 67;
		stream[13] = 1;
		reply[13] = 0;
		if (aIsc.Exchange(stream, reply) != KErrNone)
			return 68;
	}
	return KErrNone;
}

static const TInt16 KTone[] = {
	0, 535, 1060, 1567, 2048, 2493, 2896, 3250, 3547, 3784, 3956, 4061,
	4096, 4061, 3956, 3784, 3547, 3250, 2896, 2493, 2048, 1567, 1060, 535
};

static TInt CheckMixer(RIscTest& aIsc, RIscTest& aTone, TInt aPeriod, TInt32* aRing) {
	_LIT8(KSoftwareTone, "\x00\x00\x6c\x77\x2e\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
		"\xff\xff\x00\x00\x00\x01\x00\x00\xff\xff\xff\xff\xfe\x00\x00\x00"
		"\x01\x00\x00\x10\x00\x0b\x01\x00\x11\x01\x12\x88\x13\x00\x00\x41\x97\x0b\x00\x00");
	TBuf8<56> digits(KDigit);
	digits[41] = 2;
	digits[45] = 150;
	digits[47] = '9';
	digits[48] = 0;
	TBuf8<12> playing(KPlaying);
	TBuf8<12> stopped(KToneStopped);
	TBuf8<12> ended(KEnded);
	playing[6] = stopped[6] = ended[6] = 36;
	if (aTone.Open(36) != KErrNone)
		return 59;
	_LIT8(KStream, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KReply, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x00\x00");
	TBuf8<24> stream(KStream);
	TBuf8<16> reply(KReply);
	TBuf8<24> write(KWrite);
	for (TInt pass = 0; pass < 3; ++pass) {
		TBool native = pass == 2;
		stream[18] = reply[14] = write[20] = native ? 1 : 2;
		stream[13] = 2;
		if (aIsc.Exchange(stream, reply) != KErrNone)
			return 44;
		if (pass == 1 && CheckEffects(aIsc, ECut) != KErrNone)
			return 63;
		if (aTone.Exchange(digits, playing) != KErrNone)
			return 60;
		for (TInt i = 0; i < 15; ++i) {
			if (aIsc.Exchange(write, KDone) != KErrNone)
				return 46;
		}
		TAny* enable = reinterpret_cast<TAny*>(1);
		if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickEnabled, enable, NULL) != KErrNone ||
			UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone ||
			UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone ||
			UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickEnabled, NULL, NULL) != KErrNone) {
			return 51;
		}
		if (aIsc.Exchange(KStopTone, KToneStopped) != KErrNone)
			return 62;
		TUint32 sent = 0;
		for (TInt i = 0; i < 22; ++i) {
			if (i == 12 && (aTone.Exchange(KStopTone, stopped) != KErrNone || aTone.Receive(ended) != KErrNone))
				return 61;
			if (i == 4)
				sent = User::NTickCount();
			if (aIsc.Exchange(write, KDone) != KErrNone)
				return 48;
		}
		TUint32 elapsed = (User::NTickCount() - sent) * aPeriod;
		RDebug::Print(_L("PCM pass %d with DTMF: %d us"), pass, elapsed);
		if (native ? (elapsed < 360000 || elapsed > 405000) : (elapsed < 340000 || elapsed > 390000))
			return 50;
		if (native) {
			if (aTone.Exchange(KSoftwareTone, playing) != KErrNone)
				return 69;
			for (TInt i = 0; i < 16; ++i) {
				if (aIsc.Exchange(write, KDone) != KErrNone)
					return 70;
			}
			if (aTone.Receive(ended) != KErrNone)
				return 71;
		}
		stream[13] = 1;
		if (aIsc.Exchange(stream, reply) != KErrNone)
			return 49;
	}

	static const TInt KCycles[] = { 1, 5, 20, 78, 305 };
	for (TInt i = 0; i < 960; ++i) {
		TInt sample = 0;
		for (TInt band = 0; band < 5; ++band) {
			TInt phase = ((i * KCycles[band] + 10) / 20) % 48;
			TInt value = phase < 24 ? KTone[phase] : -KTone[phase - 24];
			sample += band == 0 ? 6 * value : value;
		}
		TInt offset = i / 240 * 480 + i % 240;
		aRing[offset] = aRing[offset + 240] = sample * 32;
	}
	stream[13] = 2;
	if (aIsc.Exchange(stream, reply) != KErrNone)
		return 72;
	for (TInt i = 0; i < 48; ++i) {
		if (i == 24 && CheckEffects(aIsc, EAlternating) != KErrNone)
			return 73;
		if (aIsc.Exchange(write, KDone) != KErrNone)
			return 74;
	}
	stream[13] = 1;
	return aIsc.Exchange(stream, reply);
}

static TInt CheckPlayback(RMdaifTest& aDriver, RIscTest& aIsc, TInt32* aRing, TInt aPeriod) {
	_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStarted, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x00\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStopped, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x02\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x0f\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x0f\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\xf0\x01\x34\x00\x00\x00\x00");

	if (SetVolume(aIsc, 4) != KErrNone || aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 27;
	// Prime the speaker with silence and cancel before the E71 amplifier delay expires.
	Mem::FillZ(aRing, 7680);
	TUint32 start = User::NTickCount();
	if (aIsc.Exchange(KStart, KStarted) != KErrNone || aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 76;
	if ((User::NTickCount() - start) * aPeriod >= 200000)
		return 77;
	if (aIsc.Exchange(KStop, KStopped) != KErrNone)
		return 78;
	for (TInt i = 0; i < 1920; ++i)
		aRing[i] = KTone[i % 24] * ((i / 24) & 1 ? -256 : 256);
	start = User::NTickCount();
	if (aIsc.Exchange(KStart, KStarted) != KErrNone || SetVolume(aIsc, 5) != KErrNone)
		return 79;
	if (aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 80;
	RDebug::Print(_L("First PCM after volume change in %u us"), (User::NTickCount() - start) * aPeriod);
	if (aIsc.Exchange(KStop, KStopped) != KErrNone)
		return 81;

	if (aIsc.Exchange(KDigit, KPlaying) != KErrNone || aIsc.Send(KStart) != KErrNone || aIsc.Send(KStopTone) != KErrNone)
		return 54;
	TBuf8<16> first;
	if (aIsc.ReceiveFrame(first) != KErrNone)
		return 55;
	if (first == KStarted) {
		if (aIsc.Receive(KToneStopped) != KErrNone || aIsc.Receive(KEnded) != KErrNone)
			return 56;
	} else if (first != KToneStopped || aIsc.Receive(KEnded) != KErrNone || aIsc.Receive(KStarted) != KErrNone) {
		return 57;
	}
	if (aIsc.Exchange(KStop, KStopped) != KErrNone)
		return 58;

	if (aIsc.Exchange(KDigit, KPlaying) != KErrNone)
		return 41;
	User::After(150000);
	if (aIsc.Exchange(KStart, KStarted) != KErrNone)
		return 16;
	for (TInt duration = 5; duration <= 10; duration += 5) {
		if (duration == 10) {
			if (aIsc.Exchange(KStopTone, KToneStopped) != KErrNone || aIsc.Receive(KEnded) != KErrNone)
				return 42;
			if (CheckEffects(aIsc, EBoost) != KErrNone)
				return 28;
			TBuf8<56> sequence(KDigit);
			sequence[37] = 15;
			_LIT8(KNotes, "\x04\x39\xa0\x04\x00\x8c\x04\x37\x00\x10\x0b");
			sequence.Replace(43, KNotes().Length(), KNotes);
			if (aIsc.Exchange(sequence, KPlaying) != KErrNone)
				return 52;
			TInt capture = CheckCaptureSlots(aDriver, aIsc);
			if (capture != KErrNone)
				return capture;
		}
		TInt r = CheckRate(aIsc, KWrite, KDone, duration, aPeriod);
		if (r != KErrNone)
			return r;
	}
	if (aIsc.Exchange(KStopTone, KToneStopped) != KErrNone || aIsc.Receive(KEnded) != KErrNone)
		return 53;
	TBuf8<24> wrap(KWrite);
	wrap[14] = 0x1e;
	wrap[15] = 0;
	if (aIsc.Exchange(wrap, KRejected) != KErrNone)
		return 19;
	wrap[14] = 0x0e;
	if (aIsc.Exchange(wrap, KRejected) != KErrNone)
		return 20;

	wrap[14] = 0;
	const TDesC8* frame = &wrap;
	if (aIsc.DoControl(17, &frame) != KErrNone || aIsc.Exchange(KStop, KStopped) != KErrNone)
		return 21;
	User::After(40000);
	if (aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 22;
	RIscTest tone;
	TInt mix = CheckMixer(aIsc, tone, aPeriod, aRing);
	tone.Close();
	if (mix != KErrNone)
		return mix;

	if (aIsc.Exchange(KStart, KStarted) != KErrNone || aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 23;
	aDriver.Close();
	User::After(40000);
	if (aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 24;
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
		"\x00\x00\x00\x00\x00\x00\x1e\x00\x00\x00\x3c\x00\x00\x00\x5a\x00"
		"\x00\x00\x1e\x00\x00\x00\x1e\x00\x00\x00\x02\x80\x00\x00\x1e\x00");
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x09\xf0\x01\x30\x00\x00\x00\x00");
	if (aIsc.Exchange(KRequest().Left(10), KRejected) != KErrNone)
		return 2;
	if (aIsc.Exchange(KRequest, KReply) != KErrNone)
		return 3;

	static const TUint32 KSizes[] = { 7680, 7680, 640, 7680 };
	TUint8* buffers[4];
	for (TInt i = 0; i < 4; ++i) {
		TMap map = { 0x10000000u + i * 7680u, KSizes[i], &buffers[i], 1 };
		if (aDriver.DoControl(2, &map) != KErrNone)
			return 4;
		buffers[i][0] = i + 1;
		buffers[i][KSizes[i] - 1] = i + 5;
	}
	for (TInt i = 0; i < 4; ++i) {
		if (buffers[i][0] != i + 1 || buffers[i][KSizes[i] - 1] != i + 5)
			return 5;
	}
	TUint8* address = NULL;
	TMap map = { 0x10007800, 7680, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNotSupported || address)
		return 6;
	map.iAddress = 0x10000000;
	map.iSize = 7681;
	if (aDriver.DoControl(2, &map) != KErrArgument || address)
		return 7;
	map.iSize = 7680;
	map.iResult = NULL;
	if (aDriver.DoControl(2, &map) != KErrBadDescriptor)
		return 8;
	map.iResult = &address;
	if (aDriver.DoControl(2, &map) != KErrNone || address != buffers[0])
		return 9;

	r = CheckCaptureSlots(aDriver, aIsc);
	if (r != KErrNone)
		return r;
	TRequestStatus request;
	aDriver.DoRequest(0, request);
	aDriver.Close();
	User::WaitForRequest(request);
	if (request != KErrNotSupported)
		return 10;
	r = aDriver.Open();
	if (r != KErrNone)
		return r;
	if (aDriver.DoControl(2, &map) != KErrNone || address[0] || address[7679])
		return 11;

	TUint8* directory = NULL;
	TMap lookup = { 0x08000000, 80, &directory, 0 };
	if (aDriver.DoControl(2, &lookup) != KErrNone || !directory ||
		directory[4] != 1 || directory[5] || directory[10] != 2 || directory[11])
		return 13;
	lookup.iWritable = 1;
	if (aDriver.DoControl(2, &lookup) != KErrNotSupported)
		return 14;
	lookup.iWritable = 0;
	lookup.iSize = 81;
	if (aDriver.DoControl(2, &lookup) != KErrArgument)
		return 15;
	TInt period;
	r = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL);
	if (r != KErrNone)
		return r;
	if (OpenAudio(aIsc) != KErrNone)
		return 25;
	const volatile TUint32& position = *reinterpret_cast<const volatile TUint32*>(directory + 12);
	TUint32 before = position;
	r = CheckReceiver(aDriver, aIsc, period);
	if (r != KErrNone)
		return r;
	if (position != before)
		return 75;
	r = CheckPlayback(aDriver, aIsc, reinterpret_cast<TInt32*>(address), period);
	if (r != KErrNone)
		return r;

	TRequestStatus receive = KRequestPending;
	TBuf8<64> reply;
	TPckgBuf<TUint16> needed;
	TAny* args[] = { &receive, &reply, &needed };
	r = aIsc.DoControl(4, args);
	if (r != KErrNone)
		return r;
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
