#include <e32debug.h>
#include "isc.h"

static TInt CheckWrites(RIscTest& aChannel) {
	_LIT8(KDelete, "\x00\x00\x6c\x09\x12\x00\x00\x07\x01\xdc\x10\x01\x00\xdc\x00\x08\x00\xc8\x00\x02\x00\x00\x00\x00");
	_LIT8(KDeleted, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	TBuf8<24> prepare(KDelete);
	prepare[19] = 0;
	if (aChannel.Exchange(prepare, KDeleted))
		return 10;
	prepare[18] = 0xFF;
	prepare[19] = 0xFF;
	if (aChannel.Exchange(prepare, KDeleted))
		return 9;
	_LIT8(KAdd, "\x00\x00\x6c\x09\x22\x00\x00\x07\x01\xdc\x10\x01"
		"\x00\xc8\x00\x18\xff\xfe\x03\x05\x00\x41\x00\x5e\x00\x00"
		"\x00\x2a\x00\x23\x00\x35\x00\x30\x00\x00\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x09\x16\x00\x07\x00\x01\xdd\x10\x02"
		"\x00\xfe\x00\x08\x00\xc8\x00\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	TBuf8<40> create(KAdd);
	create[16] = 0;
	create[17] = 0;
	if (aChannel.Exchange(create, KWritten))
		return 1;
	TBuf8<28> next(KWritten);
	next[19] = 10;
	if (aChannel.Exchange(KAdd, next))
		return 2;
	_LIT8(KEdit, "\x00\x00\x6c\x09\x26\x00\x00\x07\x01\xdc\x10\x01"
		"\x00\xc8\x00\x1c\x00\x01\x04\x05\x04\x1c\x04\x38\x04\x40\x00\x00"
		"\x00\x2b\x00\x31\x00\x32\x00\x33\x00\x00\x00\x00\x00\x00\x00\x00");
	if (aChannel.Exchange(KEdit, KWritten))
		return 3;
	_LIT8(KFailed, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x10\x00\x00\x00");
	if (aChannel.Exchange(KAdd, KFailed))
		return 7;
	TBuf8<44> invalid(KEdit);
	invalid[37] = 1;
	if (aChannel.Exchange(invalid, KFailed))
		return 8;
	invalid.Copy(KEdit);
	invalid[35] = 'X';
	if (aChannel.Exchange(invalid, KFailed))
		return 4;
	invalid.Copy(KEdit);
	invalid[13] = 0xDE;
	if (aChannel.Exchange(invalid, KFailed))
		return 5;
	invalid.Copy(KEdit);
	invalid[17] = 249;
	if (aChannel.Exchange(invalid, KFailed))
		return 6;
	return aChannel.Exchange(KDelete, KDeleted);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckWrites(channel);
	channel.Close();
	RDebug::Print(_L("ISI phonebook write regression result %d"), r);
	return r;
}
