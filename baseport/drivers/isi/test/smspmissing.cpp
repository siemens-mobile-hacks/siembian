#include <e32debug.h>
#include "isc.h"

static TInt CheckMissingService(RIscTest& aChannel) {
	_LIT8(KQuery, "\x00\x00\x6c\x09\x06\x00\x00\x07\x06\x13\x11\x00");
	_LIT8(KTable, "\x00\x6c\x00\x09\x12\x00\x07\x00\x06\x14\x11\x01"
		"\xff\x3f\x3f\x0f\x00\x00\x30\x00\x00\x00\x00\x00");
	if (aChannel.Exchange(KQuery, KTable))
		return 3;
	_LIT8(KInfo, "\x00\x00\x6c\x02\x06\x00\x00\x07\x06\x16\x00\x00");
	_LIT8(KNone, "\x00\x6c\x00\x02\x06\x00\x07\x00\x06\x17\x00\x00");
	if (aChannel.Exchange(KInfo, KNone))
		return 1;
	_LIT8(KRead, "\x00\x00\x6c\x02\x06\x00\x00\x07\x06\x14\x01\x00");
	_LIT8(KUnavailable, "\x00\x6c\x00\x02\x06\x00\x07\x00\x06\x15\x08\x00");
	if (aChannel.Exchange(KRead, KUnavailable))
		return 2;
	_LIT8(KClear, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x07\x12\x00\x01"
		"\x0b\x08\x01\xff\xff\xff\xff\x00");
	_LIT8(KRejected, "\x00\x6c\x00\x02\x06\x00\x07\x00\x07\x13\x08\x00");
	return aChannel.Exchange(KClear, KRejected);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckMissingService(channel);
	channel.Close();
	RDebug::Print(_L("ISI missing SMSP regression result %d"), r);
	return r;
}
