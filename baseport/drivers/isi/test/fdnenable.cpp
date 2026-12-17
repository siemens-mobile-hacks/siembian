#include <e32debug.h>
#include "isc.h"

static TInt CheckFdn(RIscTest& aChannel) {
	_LIT8(KQuery, "\x00\x00\x6c\x09\x12\x00\x00\x07\x06\xdc\x0f\x01\x00\xe4\x00\x08\x01\x00\x00\xdf\x00\x00\x00\x00");
	_LIT8(KDisabled, "\x00\x6c\x00\x09\x16\x00\x07\x00\x06\xdd\x0f\x02"
		"\x00\xdf\x00\x08\x1a\x00\x00\x00\x00\xfb\x00\x08\x01\x00\x00\x00");
	_LIT8(KEnabled, "\x00\x6c\x00\x09\x16\x00\x07\x00\x06\xdd\x0f\x02"
		"\x00\xdf\x00\x08\x19\x00\x00\x00\x00\xfb\x00\x08\x01\x00\x00\x00");
	_LIT8(KEnable, "\x00\x00\x6c\x09\x12\x00\x00\x07\x01\xdc\x10\x01\x00\xdf\x00\x08\x19\x00\x00\x00\x00\x00\x00\x00");
	TBuf8<24> update(KEnable);
#ifdef TEST_DISABLE_FDN
	update[16] = 0x1A;
	const TDesC8& before = KEnabled();
	const TDesC8& after = KDisabled();
#else
	const TDesC8& before = KDisabled();
	const TDesC8& after = KEnabled();
#endif
	if (aChannel.Exchange(KQuery, before))
		return 1;
	_LIT8(KDenied, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x10\x00\x00\x00");
	if (aChannel.Exchange(update, KDenied))
		return 2;
	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x04" "1234");
	_LIT8(KVerified, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	TBuf8<33> request;
	request.FillZ(request.MaxLength());
	request.Replace(0, KVerify().Length(), KVerify);
	if (aChannel.Exchange(request, KVerified))
		return 3;
	aChannel.Close();
	if (aChannel.Open(7) || aChannel.Exchange(update, KDenied) || aChannel.Exchange(KQuery, before))
		return 4;
	if (aChannel.Exchange(request, KVerified))
		return 5;
	TBuf8<24> invalid(update);
	invalid[16] = 0;
	if (aChannel.Exchange(invalid, KDenied) || aChannel.Exchange(KQuery, before))
		return 8;
	_LIT8(KUpdated, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	if (aChannel.Exchange(update, KUpdated))
		return 6;
	update[16] = before[16];
	if (aChannel.Exchange(update, KDenied))
		return 7;
	return aChannel.Exchange(KQuery, after);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckFdn(channel);
	channel.Close();
	RDebug::Print(_L("ISI FDN setting regression result %d"), r);
	return r;
}
