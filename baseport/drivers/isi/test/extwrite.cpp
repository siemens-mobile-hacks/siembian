#include <e32debug.h>
#include "isc.h"

static TInt WriteNumber(RIscTest& aChannel, TInt aSlot, const TDesC8& aNumber, const TDesC8& aExpected) {
	_LIT8(KHeader, "\x00\x00\x6c\x09\x00\x00\x00\x07\x01\xdc\x10\x01"
		"\x00\xc8\x00\x00\x00\x00\x02\x00\x00\x41\x00\x00");
	TBuf8<256> request(KHeader);
	request[17] = aSlot;
	request[19] = aNumber.Length() + 1;
	for (TInt i = 0; i < aNumber.Length(); ++i) {
		request.Append(0);
		request.Append(aNumber[i]);
	}
	request.Append(0);
	request.Append(0);
	while (request.Length() % 4)
		request.Append(0);
	request[15] = request.Length() - 12;
	request[4] = request.Length() - 6;
	return aChannel.Exchange(request, aExpected);
}

static TInt CheckExtensions(RIscTest& aChannel) {
	_LIT8(KWritten, "\x00\x6c\x00\x09\x16\x00\x07\x00\x01\xdd\x10\x02"
		"\x00\xfe\x00\x08\x00\xc8\x00\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	_LIT8(KShort, "+123456789012345678909");
	if (WriteNumber(aChannel, 1, KShort, KWritten))
		return 1;
	_LIT8(KFull, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x10\x00\x00\x00");
	_LIT8(KLong, "+1234567890123456789001234567890123456789123");
	if (WriteNumber(aChannel, 4, KLong, KFull))
		return 2;
	_LIT8(KDelete, "\x00\x00\x6c\x09\x12\x00\x00\x07\x01\xdc\x10\x01\x00\xdc\x00\x08\x00\xc8\x00\xf9\x00\x00\x00\x00");
	_LIT8(KDeleted, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	if (aChannel.Exchange(KDelete, KDeleted))
		return 3;
	TBuf8<28> second(KWritten);
	second[19] = 2;
	return WriteNumber(aChannel, 2, KLong, second);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckExtensions(channel);
	channel.Close();
	RDebug::Print(_L("ISI EXT1 write regression result %d"), r);
	return r;
}
