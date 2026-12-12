#include <e32debug.h>
#include "isc.h"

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
	_LIT8(KSetOther, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	_LIT8(KReadLevel, "\x00\x00\x6c\x0b\x06\x00\x00\x24\x52\x11\x05\x05");
	_LIT8(KLevel, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x52\x12\x05\x01\x02\x08\x05\x00\x00\x80\x00\x00");
	_LIT8(KReadOther, "\x00\x00\x6c\x0b\x06\x00\x00\x24\x53\x11\x04\x02");
	_LIT8(KOther, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x53\x12\x04\x01\x02\x08\x02\x00\x00\x05\x00\x00");
	_LIT8(KReset, "\x00\x00\x6c\x0b\x0a\x00\x00\x25\x00\x19\x01\x05\x05\x00\x00\x00");
	_LIT8(KResetFail, "\x00\x6c\x00\x0b\x06\x00\x24\x00\x00\x1b\x00\x00");
	_LIT8(KResetOk, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x1a\x00\x00");
	_LIT8(KCleared, "\x00\x6c\x00\x0b\x0e\x00\x24\x00\x52\x12\x05\x01\x02\x08\x05\x00\x00\x00\x00\x00");
	TBuf8<28> tooLoud(KSetOther);
	tooLoud[21] = 11;
	if (aSecond.Exchange(tooLoud, KWriteFail) != KErrNone)
		return 31;
	if (aSecond.Exchange(KSet, KWritten) != KErrNone || aSecond.Exchange(KSetOther, KWritten) != KErrNone)
		return 14;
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

	if (aSecond.Exchange(KDigit, KPlaying) != KErrNone)
		return 37;
	aSecond.Close();
	r = aSecond.Open(37);
	if (r != KErrNone)
		return r;
	User::After(100000);
	if (aSecond.Exchange(KTone, KPlaying) != KErrNone || aSecond.Receive(KEnded) != KErrNone)
		return 38;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RIscTest first;
	RIscTest second;
	TInt r = Check(first, second);
	second.Close();
	first.Close();
	RDebug::Print(_L("ISI audio regression result %d"), r);
	return r;
}
