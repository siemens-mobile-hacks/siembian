#include <e32debug.h>
#include "isc.h"

static TInt CheckUpdates(RIscTest& aChannel) {
	_LIT8(KSet, "\x00\x00\x6c\x09\x0a\x00\x00\x07\x1a\x29\x36\x00\x01\x01\x00\x00");
	_LIT8(KFailed, "\x00\x6c\x00\x09\x06\x00\x07\x00\x1a\x2a\x36\xfb");
	_LIT8(KWrittenLine, "\x00\x6c\x00\x09\x06\x00\x07\x00\x1a\x2a\x36\x01");
	_LIT8(KLine, "\x00\x00\x6c\x09\x06\x00\x00\x07\x19\x29\x35\x00");
	_LIT8(KAuxiliary, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x19\x2a\x35\x01\x00\x00\x00\x00");
	_LIT8(KPrimary, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x19\x2a\x35\x01\x01\x00\x00\x00");
	TBuf8<16> line(KSet);
	line[13] = 0;
	if (aChannel.Exchange(line, KFailed) || aChannel.Exchange(KLine, KAuxiliary))
		return 7;
	if (aChannel.Exchange(KSet, KWrittenLine) || aChannel.Exchange(KLine, KPrimary))
		return 8;
	line.Copy(KSet);
	line[12] = 0;
	if (aChannel.Exchange(line, KWrittenLine) || aChannel.Exchange(KLine, KAuxiliary))
		return 9;
	if (aChannel.Exchange(KSet, KWrittenLine))
		return 10;

	_LIT8(KWriteWaiting, "\x00\x00\x6c\x09\x12\x00\x00\x07\x0f\x2b\x01\x01"
		"\x01\xa4\x00\x0c\x01\x00\x00\x00\x0a\x05\x05\x0a");
	_LIT8(KInvalid, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0f\x2c\x01\x45");
	TBuf8<24> invalid(KWriteWaiting);
	invalid[13] = 0xA6;
	if (aChannel.Exchange(invalid, KInvalid))
		return 1;
	invalid.Copy(KWriteWaiting);
	invalid[23] = 0x1A;
	if (aChannel.Exchange(invalid, KInvalid))
		return 2;
	_LIT8(KRead, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0f\x2b\x02\x00");
	_LIT8(KBefore, "\x00\x6c\x00\x09\x16\x00\x07\x00\x0f\x2c\x02\x01\x00\x00\x00\x01"
		"\x01\xa4\x00\x0c\x01\x00\x00\x00\x05\x0a\x0a\x05");
	if (aChannel.Exchange(KRead, KBefore))
		return 3;
	_LIT8(KWritten, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0f\x2c\x01\x01");
	if (aChannel.Exchange(KWriteWaiting, KWritten))
		return 4;
	_LIT8(KAfter, "\x00\x6c\x00\x09\x16\x00\x07\x00\x0f\x2c\x02\x01\x00\x00\x00\x01"
		"\x01\xa4\x00\x0c\x01\x00\x00\x00\x0a\x05\x05\x0a");
	if (aChannel.Exchange(KRead, KAfter))
		return 5;

	_LIT8(KWriteForwarding, "\x00\x00\x6c\x09\x12\x00\x00\x07\x0a\x2d\x03\x01"
		"\x01\xa6\x00\x0c\x00\x00\x00\x00\x05\x0a\x00\x00");
	_LIT8(KUnavailable, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\x2e\x03\x10");
	invalid.Copy(KWriteForwarding);
	invalid[22] = 10;
	if (aChannel.Exchange(invalid, KUnavailable))
		return 6;
	_LIT8(KForwarded, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\x2e\x03\x01");
	return aChannel.Exchange(KWriteForwarding, KForwarded);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckUpdates(channel);
	channel.Close();
	RDebug::Print(_L("ISI CPHS write regression result %d"), r);
	return r;
}
