#include <e32debug.h>
#include "isc.h"

static TInt CheckBlocked(RIscTest& aChannel) {
	_LIT8(KStatus, "\x00\x00\x6c\x09\x06\x00\x00\x07\x07\x09\x97\x00");
	_LIT8(KSecurity, "\x00\x00\x6c\x08\x06\x00\x00\x07\x0a\x11\x00\x00");
	_LIT8(KService, "\x00\x00\x6c\x09\x06\x00\x00\x07\x06\x13\x02\x00");
#ifdef TEST_PUK_EXHAUSTED
	_LIT8(KBlocked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x23");
	_LIT8(KState, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0a\x12\x1a\x13");
	_LIT8(KUnavailable, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\x14\x02\x23");
#else
	_LIT8(KBlocked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x22");
	_LIT8(KState, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0a\x12\x03\x13");
	_LIT8(KUnavailable, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\x14\x02\x22");
#endif
	if (aChannel.Exchange(KStatus, KBlocked))
		return 1;
	if (aChannel.Exchange(KSecurity, KState))
		return 2;
	return aChannel.Exchange(KService, KUnavailable);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckBlocked(channel);
	channel.Close();
	RDebug::Print(_L("ISI blocked SIM regression result %d"), r);
	return r;
}
