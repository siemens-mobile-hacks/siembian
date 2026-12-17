#include <e32debug.h>
#include "isc.h"

static TInt CheckRejectedCard(RIscTest& aChannel) {
	_LIT8(KIndications, "\x08\x10\x09\xef");
	_LIT8(KCard, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xc0\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xc1\x00\x07");
	TInt r = aChannel.Subscribe(KIndications);
	if (r != KErrNone)
		return r;
	if (aChannel.Exchange(KCard, KRejected))
		return 1;

	_LIT8(KPinStatus, "\x00\x00\x6c\x09\x06\x00\x00\x07\x07\x09\x97\x00");
	_LIT8(KNoPinStatus, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x07");
	if (aChannel.Exchange(KPinStatus, KNoPinStatus))
		return 2;

	_LIT8(KSecurity, "\x00\x00\x6c\x08\x06\x00\x00\x07\x0a\x11\x00\x00");
	_LIT8(KInvalidSim, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0a\x12\x1e\x13");
	if (aChannel.Exchange(KSecurity, KInvalidSim))
		return 3;

	_LIT8(KQueryPin, "\x00\x00\x6c\x08\x06\x00\x00\x07\x07\x01\x02\x04");
	_LIT8(KQueryFailed, "\x00\x6c\x00\x08\x06\x00\x07\x00\x07\x03\x1e\x00");
	if (aChannel.Exchange(KQueryPin, KQueryFailed))
		return 4;

	_LIT8(KLine, "\x00\x00\x6c\x09\x06\x00\x00\x07\x2c\x29\x35\x00");
	_LIT8(KNoLine, "\x00\x6c\x00\x09\x06\x00\x07\x00\x2c\x2a\x35\x07");
	return aChannel.Exchange(KLine, KNoLine);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckRejectedCard(channel);
	channel.Close();
	RDebug::Print(_L("ISI rejected SIM regression result %d"), r);
	return r;
}
