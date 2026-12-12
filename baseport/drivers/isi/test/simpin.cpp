#include <e32debug.h>
#include "isc.h"

static TInt CheckVirtualSimPin(RIscTest& aChannel) {
	_LIT8(KSecurity, "\x00\x00\x6c\x08\x06\x00\x00\x07\x0a\x11\x00\x00");
	_LIT8(KPinRequired, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0a\x12\x02\x13");
	if (aChannel.Exchange(KSecurity, KPinRequired) != KErrNone)
		return 1;

	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x02" "123X");
	TBuf8<33> request;
	request.FillZ(request.MaxLength());
	request.Replace(0, KVerify().Length(), KVerify);
	_LIT8(KInvalid, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x09\x02\x03");
	if (aChannel.Exchange(request, KInvalid) != KErrNone)
		return 2;
	request[14] = '5';
	_LIT8(KWrong, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x09\x02\x02");
	if (aChannel.Exchange(request, KWrong) != KErrNone)
		return 3;

	_LIT8(KRead, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\x1d\x2d\x00");
	_LIT8(KLocked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0b\x1e\x2d\x02");
	if (aChannel.Exchange(KRead, KLocked) != KErrNone)
		return 4;
	request[14] = '4';
	_LIT8(KOk, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	if (aChannel.Exchange(request, KOk) != KErrNone)
		return 5;
	_LIT8(KReady, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0a\x12\x05\x13");
	if (aChannel.Exchange(KSecurity, KReady) != KErrNone)
		return 6;
	_LIT8(KImsi, "\x00\x6c\x00\x09\x0f\x00\x07\x00\x0b\x1e\x2d\x01\x08\x09\x10\x10\x10\x32\x54\x76\x98");
	return aChannel.Exchange(KRead, KImsi);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckVirtualSimPin(channel);
	channel.Close();
	RDebug::Print(_L("ISI SIM PIN regression result %d"), r);
	return r;
}
