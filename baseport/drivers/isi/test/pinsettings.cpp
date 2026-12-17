#include <e32debug.h>
#include "isc.h"

static TInt CheckSettings(RIscTest& aChannel) {
	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x02" "1234");
	_LIT8(KVerified, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	TBuf8<33> request;
	request.FillZ(request.MaxLength());
	request.Replace(0, KVerify().Length(), KVerify);
	_LIT8(KNewPin, "87654321");
	_LIT8(KLocked, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x06\x02\x03");
	TBuf8<33> change(request);
	change[9] = 4;
	change.Replace(22, 8, KNewPin);
	if (aChannel.Exchange(change, KLocked))
		return 6;
	if (aChannel.Exchange(request, KVerified))
		return 1;

	_LIT8(KInvalid, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x06\x07\x03");
	_LIT8(KChanged, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x05\x00\x00");
	change[29] = 'X';
	if (aChannel.Exchange(change, KInvalid))
		return 2;
	change[29] = '1';
	if (aChannel.Exchange(change, KChanged))
		return 3;

	_LIT8(KQuery, "\x00\x00\x6c\x08\x06\x00\x00\x07\x0c\x01\x02\x04");
	_LIT8(KDisable, "\x00\x00\x6c\x08\x11\x00\x00\x07\x0c\x01\x02\x00");
	_LIT8(KDisabled, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x02\x00\x00");
	_LIT8(KEnabled, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x02\x01\x00");
	request.FillZ(23);
	request.Replace(0, KDisable().Length(), KDisable);
	request.Replace(12, 8, KNewPin);
	if (aChannel.Exchange(request, KDisabled) || aChannel.Exchange(KQuery, KDisabled))
		return 4;
	request[11] = 1;
	if (aChannel.Exchange(request, KEnabled) || aChannel.Exchange(KQuery, KEnabled))
		return 5;

	_LIT8(KStatus, "\x00\x00\x6c\x09\x06\x00\x00\x07\x07\x09\x97\x00");
	_LIT8(KReady, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x20");
	return aChannel.Exchange(KStatus, KReady);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckSettings(channel);
	channel.Close();
	RDebug::Print(_L("ISI PIN settings regression result %d"), r);
	return r;
}
