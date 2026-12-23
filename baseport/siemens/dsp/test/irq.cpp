#include <e32debug.h>
#include "../midi_channel.h"
#include "../../../drivers/isi/test/isc.h"
#include "../../../drivers/s60mdaif/test/mdaif_test.h"
#include <e32svr.h>
#include <u32hal.h>
#include "irq.h"

static TInt CheckMidi(RSiemensMidi& aPlayer) {
	const TMidiEvent notes[] = {
		{ 0, 0x90, 69, 120, 0 },
		{ 120, 0x80, 69, 0, 0 },
		{ 120, 0x90, 72, 120, 0 },
		{ 200, 0xff, 0x2f, 0, 0 }
	};
	TPtrC8 song(reinterpret_cast<const TUint8*>(notes), sizeof(notes));
	enum TTrial { EStall, ECancel, ELost, ENormal };
	const TInt expected[] = { KErrTimedOut, KErrCancel, KErrNone, KErrNone };
	TInt lost = 0;
	for (TInt i = EStall; i <= ENormal; ++i) {
		TRequestStatus play;
		aPlayer.Play(play, song);
		User::After(450000);
		if (play != KRequestPending) {
			User::WaitForRequest(play);
			return 10;
		}
		TInt r = KErrNone;
		TUint32 start = UserSvr::HalFunction(EHalGroupSound, EReadTimeUs, NULL, NULL);
		if (i != ENormal) {
			r = UserSvr::HalFunction(EHalGroupSound, EMaskAudio, NULL, NULL);
			if (r == KErrNone) {
				User::After(40000);
				if (i == ECancel) {
					aPlayer.Stop();
				} else {
					r = UserSvr::HalFunction(EHalGroupSound, i == EStall ? EStallMidi : EDropMidi, NULL, NULL);
				}
				TInt restore = UserSvr::HalFunction(EHalGroupSound, ERestoreAudio, NULL, NULL);
				if (r == KErrNone)
					r = restore;
			}
		}
		if (r != KErrNone)
			aPlayer.Stop();
		User::WaitForRequest(play);
		TInt elapsed = TUint32(UserSvr::HalFunction(EHalGroupSound, EReadTimeUs, NULL, NULL)) - start;
		RDebug::Print(_L("MIDI IRQ trial %d injection %d status %d after %d us"), i, r, play.Int(), elapsed);
		if (r != KErrNone || play != expected[i])
			return 11 + i;
		if (i == EStall && (elapsed < 75000 || elapsed > 135000))
			return 15;
		if (i == ELost)
			lost = elapsed;
		if (i == ENormal && (lost - elapsed < 60000 || lost - elapsed > 110000))
			return 16;
	}
	return KErrNone;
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
	static const TInt16 KWave[] = { 0, 1567, 2896, 3784, 4096, 3784, 2896, 1567 };
	for (TInt i = 0; i < 1920; ++i)
		ring[i] = KWave[i % 8] * ((i / 8) & 1 ? -2040 : 2040);

	_LIT8(KStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStarted, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KStop, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x02\x32\x00\x00\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KStopped, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x02\x33\x00\x00\x00\x00\x02\x00");
	_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x00\x00");

	TInt period;
	r = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL);
	if (r != KErrNone)
		return r;
	if (aAudio.Exchange(KStart, KStarted) != KErrNone)
		return 3;
	for (TInt i = 0; i < 12; ++i) {
		if (aAudio.Exchange(KWrite, KDone) != KErrNone)
			return 4;
	}
	r = UserSvr::HalFunction(EHalGroupSound, EMaskAudio, NULL, NULL);
	if (r != KErrNone)
		return r;
	TUint32 start = User::NTickCount();
	r = aAudio.Send(KWrite);
	if (r == KErrNone) {
		User::After(40000);
		r = UserSvr::HalFunction(EHalGroupSound, EDropPcm, NULL, NULL);
	}
	TInt restore = UserSvr::HalFunction(EHalGroupSound, ERestoreAudio, NULL, NULL);
	if (r != KErrNone || restore != KErrNone || aAudio.Receive(KDone) != KErrNone)
		return 5;
	TInt elapsed = (User::NTickCount() - start) * period;
	RDebug::Print(_L("PCM lost IRQ write in %d us"), elapsed);
	if (elapsed < 95000 || elapsed > 150000)
		return 6;
	for (TInt i = 0; i < 12; ++i) {
		if (aAudio.Exchange(KWrite, KDone) != KErrNone)
			return 7;
	}
	if (aAudio.Exchange(KStop, KStopped) != KErrNone)
		return 17;
	const TMidiEvent notes[] = { { 0, 0x90, 69, 120, 0 }, { 500, 0xff, 0x2f, 0, 0 } };
	TPtrC8 song(reinterpret_cast<const TUint8*>(notes), sizeof(notes));
	TRequestStatus play;
	aPlayer.Play(play, song);
	User::After(250000);
	if (play != KRequestPending || aAudio.Exchange(KStart, KStarted) != KErrNone)
		r = 18;
	for (TInt i = 0; r == KErrNone && i < 16; ++i) {
		if (aAudio.Exchange(KWrite, KDone) != KErrNone)
			r = 19;
	}
	if (r == KErrNone)
		r = UserSvr::HalFunction(EHalGroupSound, EMaskAudio, NULL, NULL);
	if (r == KErrNone) {
		User::After(40000);
		r = UserSvr::HalFunction(EHalGroupSound, EReleasedPair, NULL, NULL);
		restore = UserSvr::HalFunction(EHalGroupSound, ERestoreAudio, NULL, NULL);
		if (r != KErrNone || restore != KErrNone)
			r = 20;
	}
	if (r == KErrNone) {
		User::After(15000);
		if (UserSvr::HalFunction(EHalGroupSound, ERefilledPair, NULL, NULL) != KErrNone)
			r = 21;
	}
	aPlayer.Stop();
	User::WaitForRequest(play);
	if (r != KErrNone)
		return r;
	if (play != KErrCancel || aAudio.Exchange(KStop, KStopped) != KErrNone)
		return 8;
	return CheckMidi(aPlayer);
}

GLDEF_C TInt E32Main() {
	RIscTest audio;
	RMdaifTest driver;
	RSiemensMidi player;
	TInt r = Check(audio, driver, player);
	player.Close();
	driver.Close();
	audio.Close();
	RDebug::Print(_L("Audio IRQ regression result %d"), r);
	return r;
}
