#include <e32debug.h>
#include "isc.h"

static TInt CheckPin2(RIscTest& aChannel) {
	_LIT8(KSecurityEvents, "\x08\x10");
	if (aChannel.Subscribe(KSecurityEvents))
		return 1;
	_LIT8(KQueryPin2, "\x00\x00\x6c\x08\x11\x00\x00\x07\x0c\x01\x04\x04"
		"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00");
#ifdef TEST_PUK_EXHAUSTED
	_LIT8(KLockState, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x03\x08\x00");
#else
	_LIT8(KLockState, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x02\x01\x00");
#endif
	if (aChannel.Exchange(KQueryPin2, KLockState))
		return 9;
	_LIT8(KChange, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x04\x04" "2468");
	_LIT8(KReplacement, "8642");
	_LIT8(KBlocked, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x06\x08\x00");
	TBuf8<33> change;
	change.FillZ(change.MaxLength());
	change.Replace(0, KChange().Length(), KChange);
	change.Replace(22, 4, KReplacement);
	if (aChannel.Exchange(change, KBlocked))
		return 2;
	_LIT8(KRead, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\x1d\x2d\x00");
	_LIT8(KImsi, "\x00\x6c\x00\x09\x0f\x00\x07\x00\x0b\x1e\x2d\x01\x08\x09\x10\x10\x10\x32\x54\x76\x98");
	if (aChannel.Exchange(KRead, KImsi))
		return 3;

	_LIT8(KRecover, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x05" "87654321");
	_LIT8(KNewPin, "2468");
	TBuf8<33> request;
	request.FillZ(request.MaxLength());
	request.Replace(0, KRecover().Length(), KRecover);
#ifdef TEST_PUK_EXHAUSTED
	_LIT8(KExhausted, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x09\x08\x00");
	request.Replace(22, 4, KNewPin);
	if (aChannel.Exchange(request, KExhausted))
		return 11;
#else
	_LIT8(KInvalid, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x09\x07\x01");
	_LIT8(KOk, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	request.Replace(22, 3, KNewPin().Left(3));
	if (aChannel.Exchange(request, KInvalid))
		return 4;
	request[25] = '8';
	if (aChannel.Exchange(request, KOk))
		return 5;

	_LIT8(KChanged, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x05\x00\x00");
	if (aChannel.Exchange(change, KChanged))
		return 6;
	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x04" "8642");
	request.FillZ(request.MaxLength());
	request.Replace(0, KVerify().Length(), KVerify);
	if (aChannel.Exchange(request, KOk))
		return 7;
#endif
	if (aChannel.Exchange(KQueryPin2, KLockState))
		return 10;
	_LIT8(KQuery, "\x00\x00\x6c\x08\x06\x00\x00\x07\x0c\x01\x02\x04");
	_LIT8(KDisabled, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x02\x00\x00");
	if (aChannel.Exchange(KQuery, KDisabled))
		return 8;
	return aChannel.Exchange(KRead, KImsi);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckPin2(channel);
	channel.Close();
	RDebug::Print(_L("ISI PIN2 regression result %d"), r);
	return r;
}
