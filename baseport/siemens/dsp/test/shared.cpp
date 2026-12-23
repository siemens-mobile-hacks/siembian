#include <e32debug.h>
#include <e32power.h>
#include "../midi_channel.h"
#include "../../../drivers/isi/test/isc.h"
#include "../../../drivers/s60mdaif/test/mdaif_test.h"
#include <e32svr.h>
#include <u32hal.h>

static const TInt16 KWave[] = { 0, 1567, 2896, 3784, 4096, 3784, 2896, 1567 };

_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
_LIT8(KStarted, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x00\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
_LIT8(KStopped, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x02\x33\x00\x00\x00\x00\x02\x00");
_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x00\x00");

static TInt SetMediaEq(RIscTest& aAudio, TBool aEnable) {
	_LIT8(KHeader, "\x00\x00\x6c\xf3\xba\x01\x00\x25\x04\x51\x00\x00\x00\x03\x00\x02\x00\x32\x01\x94");
	_LIT8(KBypass, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x04\x51\x00\x00\x00\x03\x00\x00\x00\x00\x00\x00");
	_LIT8(KApplied, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x04\x52\x00\x00");
#ifdef AUDIO_CONTROL
	aEnable = EFalse;
#endif
	if (!aEnable)
		return aAudio.Exchange(KBypass, KApplied);
	TBuf8<448> effects(KHeader);
	effects.AppendFill(0, effects.MaxLength() - effects.Length());
	for (TInt band = 0; band < 5; ++band) {
		effects[310 + 24 * band] = 0x3f;
		effects[311 + 24 * band] = 0x80;
	}
	effects[382] = 0x3e;
	effects[421] = 0x33;
	effects[423] = 0x44;
	return aAudio.Exchange(effects, KApplied);
}

static TInt CheckRange(RIscTest& aAudio, RSiemensMidi& aPlayer, TInt32* aRing) {
	const TMidiEvent range[] = {
		{ 360, 0xc0, 0, 0, 0 },
		{ 360, 0x90, 66, 127, 0 },
		{ 525, 0x80, 66, 0, 0 },
		{ 540, 0xc0, 40, 0, 0 },
		{ 540, 0x90, 66, 127, 0 },
		{ 705, 0x80, 66, 0, 0 },
		{ 720, 0xc0, 73, 0, 0 },
		{ 720, 0x90, 66, 127, 0 },
		{ 885, 0x80, 66, 0, 0 },
		{ 940, 0xff, 0x2f, 0, 0 }
	};
	TInt r = aPlayer.SetRepeats(0, 0);
	if (r != KErrNone)
		return r;
	TPtrC8 events(reinterpret_cast<const TUint8*>(range), sizeof(range));
	TRequestStatus play;
	aPlayer.Play(play, events);
	User::After(100000);
	if (play == KRequestPending && !aPlayer.PositionSlots()) {
		TBuf8<16> busy(KStarted);
		busy[13] = 1;
		r = aAudio.Exchange(KStart, busy);
		RDebug::Print(_L("MIDI pending open PCM busy check %d"), r);
		User::After(200000);
	}
	if (r == KErrNone) {
		TInt position = aPlayer.PositionSlots();
		if (position < 125)
			User::After((125 - position) * 4000);
		r = aAudio.Exchange(KStart, KStarted);
	}
	const TInt KGain[] = { 2040, 255, 1020 };
	for (TInt block = 0; block < 13 && r == KErrNone; ++block) {
		TInt gain = KGain[block ? (block - 1) % 3 : 0];
		for (TInt i = 0; i < 1920; ++i) {
			TBool negative = (i / 8) & 1;
			aRing[i] = KWave[i % 8] * (negative ? -gain : gain);
		}
		TInt writes = block == 12 ? 17 : 12;
		for (TInt i = 0; i < writes && r == KErrNone; ++i)
			r = aAudio.Exchange(KWrite, KDone);
	}
	if (r == KErrNone)
		r = aAudio.Exchange(KStop, KStopped);
	if (r != KErrNone)
		aPlayer.Stop();
	User::WaitForRequest(play);
	if (r != KErrNone)
		return r;
	if (play.Int() != KErrNone)
		return play.Int();
	return aPlayer.SetRepeats(2, 0);
}

static TInt CheckNativeOverlap(RIscTest& aAudio, RSiemensMidi& aPlayer, TInt32* aRing, const TDesC8& aSong, TRequestStatus& aPlay) {
	TBuf8<24> start(KStart);
	TBuf8<16> response(KStarted);
	TBuf8<24> stop(KStop);
	TBuf8<16> stopped(KStopped);
	TBuf8<24> write(KWrite);
	start[18] = response[14] = stop[18] = stopped[14] = write[20] = 1;
	for (TInt i = 0; i < 1920; ++i)
		aRing[i] = KWave[i % 8] * ((i / 8) & 1 ? -255 : 255);
	if (aAudio.Exchange(start, response) != KErrNone)
		return 9;
	TInt r = KErrNone;
	for (TInt i = 0; i < 6 && r == KErrNone; ++i)
		r = aAudio.Exchange(write, KDone);
	if (r == KErrNone) {
		aPlayer.Play(aPlay, aSong);
		for (TInt i = 0; i < 6 && r == KErrNone; ++i)
			r = aAudio.Exchange(write, KDone);
		TInt position = aPlayer.PositionSlots();
		aPlayer.Stop();
		User::WaitForRequest(aPlay);
		if (r == KErrNone && (position <= 0 || aPlay.Int() != KErrCancel))
			r = 10;
	}
	if (aAudio.Exchange(stop, stopped) != KErrNone)
		return 11;
	if (r != KErrNone)
		return r;

	aPlayer.Play(aPlay, aSong);
	User::After(500000);
	response[13] = 1;
	r = aAudio.Exchange(start, response);
	if (r != KErrNone) {
		aPlayer.Stop();
		User::WaitForRequest(aPlay);
	}
	return r;
}

static TInt Standby(TAny*) {
	TInt r = Power::EnableWakeupEvents(EPwStandby);
	if (r != KErrNone)
		return r;
	return Power::PowerDown();
}

static TInt Check(RIscTest& aAudio, RMdaifTest& aDriver, RSiemensMidi& aPlayer) {
	TInt r = aAudio.Open(37);
	if (r != KErrNone)
		return r;
	_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
	_LIT8(KOpened, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x01\x01\x00");
	_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	_LIT8(KSpeaker, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	if (aAudio.Exchange(KOpen, KOpened) != KErrNone || aAudio.Exchange(KSpeaker, KWritten) != KErrNone ||
		aAudio.Exchange(KEnable, KWritten) != KErrNone)
		return 1;
	r = aPlayer.Open();
	if (r != KErrNone)
		return r;
	r = User::LoadLogicalDevice(_L("AAMdaifDriver.ldd"));
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	r = aDriver.Open();
	if (r != KErrNone)
		return r;
	TUint8* address = NULL;
	TMap map = { 0x10000000, 7680, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNone)
		return 2;
	TInt32* ring = reinterpret_cast<TInt32*>(address);
	const TMidiEvent notes[] = {
		{ 0, 0x90, 66, 120, 0 },
		{ 100, 0x90, 66, 120, 0 },
		{ 200, 0xff, 0x2f, 0, 0 }
	};
	TPtrC8 song(reinterpret_cast<const TUint8*>(notes), sizeof(notes));
	r = aPlayer.SetPitch(300);
	if (r != KErrNone)
		return r;
	r = aPlayer.SetRate(125000);
	if (r != KErrNone)
		return r;
	r = aPlayer.SetRepeats(2, 0);
	if (r != KErrNone)
		return r;
	TInt period;
	r = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL);
	if (r != KErrNone)
		return r;
	for (TInt pass = 0; pass < 2; ++pass) {
		TBool pcmFirst = pass == 0;
		TRequestStatus play;
		if (!pcmFirst) {
			r = aPlayer.SetVolume(5);
			if (r != KErrNone)
				return r;
			r = CheckRange(aAudio, aPlayer, ring);
			if (r != KErrNone)
				return r;
			r = CheckNativeOverlap(aAudio, aPlayer, ring, song, play);
			if (r != KErrNone)
				return r;
		}
		for (TInt i = 0; i < 1920; ++i)
			ring[i] = KWave[i % 8] * ((i / 8) & 1 ? -2040 : 2040);
		r = aAudio.Exchange(KStart, KStarted);
		TUint32 start = 0;
		TInt writes = pcmFirst ? 65 : 110;
		TBool playing = !pcmFirst;
		RThread power;
		TRequestStatus standby;
		for (TInt i = 0; r == KErrNone && i < writes; ++i) {
			if (pcmFirst && i == 15) {
				aPlayer.Play(play, song);
				playing = ETrue;
			}
			if (i == 19 || i == 39) {
				r = SetMediaEq(aAudio, i == 19);
				if (r != KErrNone)
					break;
			}
			if (i == 28 || i == 43) {
				r = aPlayer.SetVolume(i == 28 ? 0 : 15);
				if (r != KErrNone)
					break;
			}
			if (i == 22) {
				r = power.Create(KNullDesC, Standby, KDefaultStackSize, NULL, NULL);
				if (r != KErrNone)
					break;
				power.Logon(standby);
				if (standby != KRequestPending) {
					power.Kill(KErrCancel);
					r = standby.Int();
					break;
				}
				power.Resume();
			}
			r = aAudio.Exchange(KWrite, KDone);
			if (i == 25)
				start = User::NTickCount();
			if (i == 50) {
				TUint32 elapsed = (User::NTickCount() - start) * period;
				RDebug::Print(_L("MIDI overlap %d, 25 PCM writes in %d us"), pass, elapsed);
				if (standby == KRequestPending)
					r = KErrTimedOut;
				if (elapsed < 480000 || elapsed > 520000 || play != KRequestPending)
					r = KErrGeneral;
			}
		}
		if (power.Handle()) {
			User::WaitForRequest(standby);
			RDebug::Print(_L("MIDI standby pass %d result %d"), pass, standby.Int());
			if (r == KErrNone)
				r = power.ExitType() == EExitKill ? standby.Int() : KErrGeneral;
			power.Close();
		}
		if (r == KErrNone && (play == KRequestPending) != pcmFirst)
			r = KErrGeneral;
		if (r == KErrNone && pcmFirst) {
			r = aAudio.Exchange(KStop, KStopped);
			User::After(300000);
			if (r == KErrNone)
				r = aAudio.Exchange(KStart, KStarted);
			for (TInt i = 0; r == KErrNone && i < 36; ++i) {
				if (i == 1) {
					r = aPlayer.FadeOut(120000);
					if (r != KErrNone)
						break;
				}
				if (i == 10)
					start = User::NTickCount();
				r = aAudio.Exchange(KWrite, KDone);
			}
			TUint32 elapsed = (User::NTickCount() - start) * period;
			RDebug::Print(_L("MIDI PCM restart in %d us"), elapsed);
			if (r == KErrNone && (elapsed < 500000 || elapsed > 540000))
				r = KErrGeneral;
			if (r == KErrNone)
				r = aAudio.Exchange(KStop, KStopped);
		}
		if (playing) {
			if (r != KErrNone)
				aPlayer.Stop();
			User::WaitForRequest(play);
			if (r == KErrNone)
				r = play.Int();
		}
		if (r != KErrNone)
			return r;
	}

	if (aAudio.Exchange(KStop, KStopped) != KErrNone)
		return 6;
	static const TInt16 KSecond[] = { 0, 1060, 2048, 2896, 3547, 3956, 4096, 3956, 3547, 2896, 2048, 1060 };
	for (TInt i = 0; i < 1920; ++i) {
		TInt phase = ((i / 240) & 1) ? i * 2 : i;
		ring[i] = KSecond[phase % 12] * ((phase / 12) & 1 ? -2040 : 2040);
	}
	if (aAudio.Exchange(KStart, KStarted) != KErrNone)
		return 4;
	TUint32 start = 0;
	const TInt primeWrites = 6;
	for (TInt i = 0; i < primeWrites + 20; ++i) {
		if (i == primeWrites)
			start = User::NTickCount();
		if (aAudio.Exchange(KWrite, KDone) != KErrNone)
			return 7;
	}
	TUint32 elapsed = (User::NTickCount() - start) * period;
	RDebug::Print(_L("MIDI replacement PCM in %d us"), elapsed);
	if (elapsed < 380000 || elapsed > 420000)
		return KErrGeneral;
	if (aAudio.Exchange(KStop, KStopped) != KErrNone)
		return 8;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RIscTest audio;
	RMdaifTest driver;
	RSiemensMidi player;
	TInt r = Check(audio, driver, player);
	player.Close();
	driver.Close();
	audio.Close();
	RDebug::Print(_L("MIDI shared regression result %d"), r);
	return r;
}
