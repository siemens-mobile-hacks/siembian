#include <e32debug.h>
#include "isc.h"
#include "spn.h"

static TInt CheckCphs(RIscTest& aChannel) {
	_LIT8(KOperator, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\x33\x3e\x00");
	_LIT8(KName, "\x00\x6c\x00\x09\x38\x00\x07\x00\x0e\x34\x3e\x01"
		"\x00\x40\x00\x41\x00\x5e\x20\xac\x00\xa3");
	TBuf8<62> expectedName(KName);
	expectedName.AppendFill(0, 62 - expectedName.Length());
	if (aChannel.Exchange(KOperator, expectedName))
		return 70;
	_LIT8(KLine, "\x00\x00\x6c\x09\x06\x00\x00\x07\x19\x29\x35\x00");
	_LIT8(KPrimary, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x19\x2a\x35\x01\x01\x00\x00\x00");
	if (aChannel.Exchange(KLine, KPrimary))
		return 10;
	_LIT8(KWaiting, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0f\x2b\x02\x00");
	_LIT8(KMessages, "\x00\x6c\x00\x09\x16\x00\x07\x00\x0f\x2c\x02\x01\x00\x00\x00\x01"
		"\x01\xa4\x00\x0c\x01\x00\x00\x00\x0a\x05\x05\x0a");
	if (aChannel.Exchange(KWaiting, KMessages))
		return 1;
	_LIT8(KForwarding, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\x2d\x04\x00");
	_LIT8(KLines, "\x00\x6c\x00\x09\x16\x00\x07\x00\x0e\x2e\x04\x01\x00\x00\x00\x01"
		"\x01\xa6\x00\x0c\x01\x00\x00\x00\x05\x0a\x00\x00");
	if (aChannel.Exchange(KForwarding, KLines))
		return 2;
	_LIT8(KRead, "\x00\x00\x6c\x09\x14\x00\x00\x07\x0c\xba\x64\x00\xff\xff\x00\x00\x3f\x00\x7f\x20\x6f\x46\x00\x00\x00\x00");
	_LIT8(KProvider, "\x00\x6c\x00\x09\x1b\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x11"
		"\x01" "ABCDEFGHIJKLMNOP");
	if (aChannel.Exchange(KRead, KProvider))
		return 3;
	_LIT8(KProviderName, "\x00\x6c\x00\x09\x2a\x00\x07\x00\x0e\x22\x2c\x01"
		"\x00\x41\x00\x42\x00\x43\x00\x44\x00\x45\x00\x46\x00\x47\x00\x48"
		"\x00\x49\x00\x4a\x00\x4b\x00\x4c\x00\x4d\x00\x4e\x00\x4f\x00\x50\x00\x00\x01\x01");
	if (aChannel.Exchange(KProviderNameRequest, KProviderName))
		return 72;
	TBuf8<26> request(KRead);
	request[21] = 0x14;
	_LIT8(KRawName, "\x00\x6c\x00\x09\x2a\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x20"
		"\x00\x41\x1b\x14\x1b\x65\x01");
	TBuf8<48> rawName(KRawName);
	rawName.AppendFill(0xFF, 48 - rawName.Length());
	if (aChannel.Exchange(request, rawName))
		return 71;
	request[21] = 0x15;
	_LIT8(KProfile, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x04\x01\x88\x02\x40");
	if (aChannel.Exchange(request, KProfile))
		return 4;
	request[21] = 0x48;
	_LIT8(KTooLong, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0c\xbb\x64\x24\x00\x00\x00\x00");
	if (aChannel.Exchange(request, KTooLong))
		return 5;
	request[12] = 0;
	request[13] = 82;
	if (aChannel.Exchange(request, KTooLong))
		return 6;
	request[13] = 80;
	_LIT8(KCbmid, "\x00\x6c\x00\x09\x5a\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x50\x10\x01\x10\x02");
	TBuf8<96> identifiers;
	if (aChannel.Send(request) || aChannel.ReceiveFrame(identifiers))
		return 7;
	TBuf8<96> broadcast(KCbmid);
	broadcast.AppendFill(0xFF, 76);
	if (identifiers != broadcast)
		return 8;
	request[25] = 252;
	request[13] = 2;
	_LIT8(KLast, "\x00\x6c\x00\x09\x0c\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x02\xff\xff");
	if (aChannel.Exchange(request, KLast))
		return 9;
	_LIT8(KCsp, "\x00\x00\x6c\x09\x07\x00\x00\x07\x06\x31\x3b\x00\x00");
	_LIT8(KServices, "\x00\x6c\x00\x09\x46\x00\x07\x00\x06\x32\x3b\x01\x00\x00\x00\x00"
		"\x01\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x01");
	TInt r = aChannel.Send(KCsp);
	if (r != KErrNone)
		return r;
	TBuf8<76> reply;
	r = aChannel.ReceiveFrame(reply);
	if (r != KErrNone)
		return r;
	TBuf8<76> expected(KServices);
	expected.AppendFill(0, 76 - expected.Length());
	return reply == expected ? KErrNone : KErrCorrupt;
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckCphs(channel);
	channel.Close();
	RDebug::Print(_L("ISI CPHS regression result %d"), r);
	return r;
}
