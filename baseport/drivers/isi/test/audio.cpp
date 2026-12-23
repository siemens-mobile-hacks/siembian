#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "isc.h"

static TInt CheckClick() {
	TAny* on = reinterpret_cast<TAny*>(1);
	TBool state = EFalse;
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickEnabled, on, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClickEnabled, &state, NULL) != KErrNone || !state) {
		return 40;
	}
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone) {
		return 41;
	}
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickOverridden, on, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClickOverridden, &state, NULL) != KErrNone || !state ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone) {
		return 42;
	}
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickOverridden, NULL, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickEnabled, NULL, NULL) != KErrNone) {
		return 43;
	}
	return KErrNone;
}

static void SetTune(TDes8& aFrame, const TDesC8& aTemplate, const TDesC8& aCode) {
	aFrame.Copy(aTemplate.Left(40));
	aFrame.Append(aCode);
	aFrame.AppendFill(0, 4 + ((-aCode.Length()) & 3));
	aFrame[4] = aFrame.Length() - 6;
	aFrame[35] = aFrame.Length() - 36;
	aFrame[37] = aCode.Length() + 1;
}

static TInt Check(RIscTest& aFirst, RIscTest& aSecond) {
	TInt r = aFirst.Open(36);
	if (r != KErrNone)
		return r;
	r = aSecond.Create(36);
	if (r != KErrAlreadyExists)
		return 1;
	r = aSecond.Open(37);
	if (r != KErrNone)
		return r;

	_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
	_LIT8(KOpened, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x01\x01\x00");
	if (aSecond.Exchange(KOpen, KOpened) != KErrNone)
		return 2;
	_LIT8(KClose, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x07\x04\x01\x00");
	_LIT8(KWrongOwner, "\x00\x6c\x00\x0b\x06\x00\x24\x00\x07\x06\x00\x00");
	_LIT8(KClosed, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x07\x05\x00\x00");
	_LIT8(KExpired, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x07\x06\x00\x00");
	if (aFirst.Exchange(KClose, KWrongOwner) != KErrNone)
		return 3;
	if (aSecond.Exchange(KClose, KClosed) != KErrNone)
		return 4;
	if (aSecond.Exchange(KClose, KExpired) != KErrNone)
		return 5;

	_LIT8(KRead, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x0e\x11\x06\x02");
	_LIT8(KReadFail, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x0e\x13\x06\x02\x00\x00\x00\x00");
	if (aSecond.Exchange(KRead, KReadFail) != KErrNone)
		return 6;
	_LIT8(KAnd, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x0d\x04\xff\xf1\x00\x00\x00\x00\x00\x00");
	_LIT8(KOr, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x0d\x03\x12\x0e\x00\x00\x00\x00\x00\x00");
	_LIT8(KWriteFail, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x16\x00\x00\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	if (aSecond.Exchange(KOr, KWriteFail) != KErrNone)
		return 7;
	if (aSecond.Exchange(KOpen, KOpened) != KErrNone || aSecond.Exchange(KOr, KWritten) != KErrNone)
		return 8;
	_LIT8(KMic, "\x00\x00\x6c\x0b\x1e\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x02"
		"\x03\x08\x00\x00\x00\x01\x00\x00\x03\x08\x0e\x03\x00\x01\x00\x00\x00\x00\x00\x00");
	if (aSecond.Exchange(KMic, KWritten) != KErrNone)
		return 90;
	if (aSecond.Exchange(KAnd, KWritten) != KErrNone)
		return 9;
	_LIT8(KMask, "\x00\x00\x6c\x0b\x06\x00\x00\x24\x51\x11\x05\x0d");
	_LIT8(KMasked, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x51\x12\x05\x01\x02\x08\x0d\x00\x12\x00\x00\x00");
	if (aFirst.Exchange(KMask, KMasked) != KErrNone)
		return 10;
	_LIT8(KBadBatch, "\x00\x00\x6c\x0b\x1e\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x02"
		"\x03\x08\x0d\x03\x00\x04\x00\x00\x03\x08\x0d\xff\x00\x00\x00\x00\x00\x00\x00\x00");
	if (aSecond.Exchange(KBadBatch, KWriteFail) != KErrNone)
		return 11;
	if (aFirst.Exchange(KMask, KMasked) != KErrNone)
		return 12;
	_LIT8(KSet, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x05\x00\x00\x80\x00\x00\x00\x00\x00\x00");
	_LIT8(KToneLevels, "\x00\x00\x6c\x0b\x1e\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x02"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x03\x08\x05\x00\x00\x07\x00\x00\x00\x00\x00\x00");
	_LIT8(KReadTone, "\x00\x00\x6c\x0b\x06\x00\x00\x24\x54\x11\x04\x05");
	_LIT8(KToneLevel, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x54\x12\x04\x01\x02\x08\x05\x00\x00\x07\x00\x00");
	_LIT8(KReadLevel, "\x00\x00\x6c\x0b\x06\x00\x00\x24\x52\x11\x05\x05");
	_LIT8(KLevel, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x52\x12\x05\x01\x02\x08\x05\x00\x00\x80\x00\x00");
	_LIT8(KReadOther, "\x00\x00\x6c\x0b\x06\x00\x00\x24\x53\x11\x04\x02");
	_LIT8(KOther, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x53\x12\x04\x01\x02\x08\x02\x00\x00\x05\x00\x00");
	_LIT8(KReset, "\x00\x00\x6c\x0b\x0a\x00\x00\x25\x00\x19\x01\x05\x05\x00\x00\x00");
	_LIT8(KResetFail, "\x00\x6c\x00\x0b\x06\x00\x24\x00\x00\x1b\x00\x00");
	_LIT8(KResetOk, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x1a\x00\x00");
	_LIT8(KCleared, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x52\x12\x05\x01\x02\x08\x05\x00\x00\x00\x00\x00");
	TBuf8<36> tooLoud(KToneLevels);
	tooLoud[21] = 11;
	if (aSecond.Exchange(tooLoud, KWriteFail) != KErrNone)
		return 31;
	if (aSecond.Exchange(KSet, KWritten) != KErrNone || aSecond.Exchange(KToneLevels, KWritten) != KErrNone)
		return 14;
	if (aFirst.Exchange(KReadTone, KToneLevel) != KErrNone)
		return 91;
	if (aFirst.Exchange(KReset, KResetFail) != KErrNone || aFirst.Exchange(KReadLevel, KLevel) != KErrNone)
		return 15;
	if (aSecond.Exchange(KReset, KResetOk) != KErrNone || aFirst.Exchange(KReadLevel, KCleared) != KErrNone)
		return 16;
	if (aFirst.Exchange(KReadOther, KOther) != KErrNone || aFirst.Exchange(KMask, KMasked) != KErrNone)
		return 17;

	const TDesC8* frame = &KOpen;
	if (aSecond.DoControl(17, &frame) != KErrNone)
		return 18;
	TBuf8<1> shortBuffer;
	TPckgBuf<TUint16> needed;
	TRequestStatus receive = KRequestPending;
	TAny* args[] = {&receive, &shortBuffer, &needed};
	if (aSecond.DoControl(4, args) != KErrNone)
		return 19;
	User::WaitForRequest(receive);
	if (receive != KErrNoMemory || needed() != KOpened().Length())
		return 20;
	if (aSecond.DoControl(15) != KErrNone || aSecond.Attach(37) != KErrNone)
		return 21;
	if (aSecond.Exchange(KClose, KExpired) != KErrNone)
		return 22;

	receive = KRequestPending;
	TRequestStatus notify = KRequestPending;
	TRequestStatus close = KRequestPending;
	TRequestStatus* notification = &notify;
	TRequestStatus* closing = &close;
	if (aSecond.DoControl(4, args) != KErrNone || aSecond.DoControl(7, &notification) != KErrNone ||
		aSecond.DoControl(14, &closing) != KErrNone) {
		aSecond.Close();
		return 23;
	}
	User::WaitForRequest(close);
	if (receive == KRequestPending || notify == KRequestPending)
		aSecond.Close();
	User::WaitForRequest(receive);
	User::WaitForRequest(notify);
	if (!aSecond.Handle() || receive != KErrCancel || notify != KErrCancel || close != KErrNone)
		return 24;
	aSecond.Close();
	r = aSecond.Open(37);
	if (r != KErrNone)
		return r;
	if (aSecond.Exchange(KClose, KExpired) != KErrNone)
		return 25;

	_LIT8(KMdaifStart, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	_LIT8(KMdaifWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x0f\x00\x00\x01\x00\x01\x02\x00\x00\x00");
	frame = &KMdaifStart;
	if (aSecond.DoControl(17, &frame) != KErrPermissionDenied)
		return 27;
	frame = &KMdaifWrite;
	if (aSecond.DoControl(17, &frame) != KErrPermissionDenied)
		return 28;

	_LIT8(KVibra, "\x00\x00\x6c\x1c\x0a\x00\x00\x25\x03\x67\x40\x00\x03\xff\xff\xff");
	_LIT8(KVibraOk, "\x00\x6c\x00\x1c\x06\x00\x25\x00\x03\x68\x00\x00");
	_LIT8(KVibraError, "\x00\x6c\x00\x1c\x06\x00\x25\x00\x03\x68\x01\x00");
	if (aSecond.Exchange(KVibra, KVibraOk) != KErrNone)
		return 33;
	TBuf8<16> invalidVibra(KVibra);
	invalidVibra[11] = 0x80;
	if (aSecond.Exchange(invalidVibra, KVibraError) != KErrNone)
		return 34;

	_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");
	if (aSecond.Exchange(KOpen, KOpened) != KErrNone || aSecond.Exchange(KEnable, KWritten) != KErrNone)
		return 36;
	_LIT8(KTone, "\x00\x00\x6c\x77\x2e\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
		"\xff\xff\x00\x00\x00\x01\x00\x00\xff\xff\xff\xff\xfe\x01\x00\x00"
		"\x01\x00\x00\x10\x00\x06\x01\x00\x11\x0a\x76\x02\x0b\x00\x00\x00\x00\x00\x00\x00");
	_LIT8(KPlaying, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x02\x00\x00");
	_LIT8(KStop, "\x00\x00\x6c\x77\x06\x00\x00\x25\x01\x07\x00\x00");
	_LIT8(KStopped, "\x00\x6c\x00\x77\x06\x00\x25\x00\x01\x08\x00\x00");
	_LIT8(KEnded, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x09\x00\x00");
	_LIT8(KDigit, "\x00\x00\x6c\x77\x32\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
		"\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
		"\x01\x00\x00\x14\x00\x0c\x01\x00\x11\x01\x0f\x04\x31\x00\x04\x00\x64\x10\x0b\x00\x00\x00\x00\x00");
	_LIT8(KUnavailable, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x02\x01\x00");
	if (aSecond.Exchange(KTone, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 26;
	User::After(100000);
	TBuf8<52> sustained(KTone);
	sustained[43] = 15;
	if (aSecond.Exchange(sustained, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 39;
	User::After(100000);
	TBuf8<56> invalid(KDigit);
	invalid[37] = 14;
	if (aSecond.Exchange(invalid, KUnavailable) != KErrNone)
		return 29;
	_LIT8(KDual, "\x00\x00\x6c\x77\x36\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
		"\xff\xff\x00\x00\x00\x01\x00\x00\xff\xff\xff\xff\xfe\x00\x00\x00"
		"\x01\x00\x00\x18\x00\x0f\x01\x13\x11\x01\x12\xb8\x01\x70\x03\x00\x00\x41\x78\x42\x78\x0b\x00\x00\x00\x00\x00\x00");
	if (aSecond.Exchange(KDual, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 35;
	if (aSecond.Exchange(KDigit, KPlaying) != KErrNone)
		return 30;
	User::After(250000);
	if (aSecond.Exchange(KStop, KStopped) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 32;

	TBuf8<12> playReply;
	if (aSecond.Send(KDigit) != KErrNone || aSecond.Send(KStop) != KErrNone)
		return 40;
	if (aSecond.ReceiveFrame(playReply) != KErrNone || aSecond.Receive(KStopped) != KErrNone)
		return 41;
	if (playReply == KPlaying) {
		if (aSecond.Receive(KEnded) != KErrNone)
			return 42;
	} else if (playReply != KUnavailable) {
		return 43;
	}
	RDebug::Print(_L("Tone cancelled during open %d"), playReply == KUnavailable);
	if (aSecond.Exchange(KDigit, KPlaying) != KErrNone)
		return 37;
	aSecond.Close();
	r = aSecond.Open(37);
	if (r != KErrNone)
		return r;
	User::After(100000);
	if (aSecond.Exchange(KTone, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 38;
	TInt period;
	if (UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL) != KErrNone)
		return 47;
	_LIT8(KAvkon407, "\x11\x0a\x02\xfc\x0a\x80\x4e\x14\x0a\x7f\x0b");
	_LIT8(KAvkon408, "\x11\x0a\x02\xfc\x0a\x80\x4e\x00\x0b");
	_LIT8(KAvkon409, "\x11\x0a\x02\xfc\x4e\x64\x05\x04\x40\x64\x06\x07\x0b");
	TBuf8<60> tune;
	SetTune(tune, KTone, KAvkon407);
	if (aSecond.Exchange(tune, KPlaying) != KErrNone)
		return 48;
	TUint32 start = User::NTickCount();
	if (aSecond.Receive(KEnded) != KErrNone)
		return 49;
	TInt elapsed = (User::NTickCount() - start) * period;
	if (elapsed < 200000 || elapsed > 300000)
		return 50;
	SetTune(tune, KTone, KAvkon408);
	if (aSecond.Exchange(tune, KPlaying) != KErrNone)
		return 51;
	User::After(350000);
	if (aSecond.Exchange(KStop, KStopped) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 52;
	SetTune(tune, KTone, KAvkon409);
	if (aSecond.Exchange(tune, KPlaying) != KErrNone)
		return 53;
	start = User::NTickCount();
	if (aSecond.Receive(KEnded) != KErrNone)
		return 54;
	elapsed = (User::NTickCount() - start) * period;
	RDebug::Print(_L("Avkon 0409 completed in %d us"), elapsed);
	if (elapsed < 5000000 || elapsed > 5150000)
		return 55;
	_LIT8(KAvkon, "\x11\x0a\x67\x08\x40\x0b\x6e\x06\x6c\x06\x6e\x06\x73\x09\x0b");
	SetTune(tune, KTone, KAvkon);
	if (aSecond.Exchange(tune, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 44;
	_LIT8(KRepeat, "\x11\x0a\x05\x02\x4e\x0a\x40\x0a\x06\x11\x14\x6e\x0a\x0b");
	SetTune(tune, KTone, KRepeat);
	tune[48] = 0x05;
	if (aSecond.Exchange(tune, KUnavailable) != KErrNone)
		return 45;
	tune[48] = 0x06;
	if (aSecond.Exchange(tune, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 46;
	_LIT8(KCamera, "\x11\x06\x76\x0a\x0b");
	SetTune(tune, KTone, KCamera);
	if (aSecond.Exchange(tune, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 56;

	TBuf8<60> fallback(KDual);
	fallback[45] = 0x88;
	fallback[46] = 0x13;
	if (aSecond.Exchange(fallback, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 57;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RIscTest first;
	RIscTest second;
	TInt r = CheckClick();
	if (r == KErrNone) {
		// Allow the cold PASIC wake-up and seven click periods before switching the speaker route.
		User::After(10000);
		r = Check(first, second);
	}
	second.Close();
	first.Close();
	RDebug::Print(_L("ISI audio regression result %d"), r);
	return r;
}
