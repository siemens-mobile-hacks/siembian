#include <e32debug.h>
#include "isc.h"

static TInt CheckAuxiliaryLine(RIscTest& aChannel) {
	_LIT8(KUnknown, "\x00\x00\x6c\x09\x06\x00\x00\x07\x2b\x29\xff\x00");
	_LIT8(KUnsupported, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x2b\xf0\x01\x29\x00\x00\x00\x00");
	if (aChannel.Exchange(KUnknown, KUnsupported))
		return 1;
	_LIT8(KLong, "\x00\x00\x6c\x09\x07\x00\x00\x07\x2b\x29\x35\x00\x00");
	if (aChannel.Exchange(KLong, KUnsupported))
		return 2;
	_LIT8(KSet, "\x00\x00\x6c\x09\x0a\x00\x00\x07\x1a\x29\x36\x00\x01\x01\x00\x00");
	if (aChannel.Send(KSet) != KErrPermissionDenied)
		return 3;
	_LIT8(KLine, "\x00\x00\x6c\x09\x06\x00\x00\x07\x2c\x29\x35\x00");
	_LIT8(KAuxiliary, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x2c\x2a\x35\x01\x00\x00\x00\x00");
	if (aChannel.Exchange(KLine, KAuxiliary))
		return 4;
	_LIT8(KPadded, "\x00\x00\x6c\x09\x06\x00\x00\x07\x2d\x29\x35\xff");
	_LIT8(KSameLine, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x2d\x2a\x35\x01\x00\x00\x00\x00");
	return aChannel.Exchange(KPadded, KSameLine);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckAuxiliaryLine(channel);
	channel.Close();
	RDebug::Print(_L("ISI ALS regression result %d"), r);
	return r;
}
