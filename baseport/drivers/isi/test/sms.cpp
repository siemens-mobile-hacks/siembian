#include <e32debug.h>
#include "isc.h"

#include "sms.h"

static TInt CheckSms(RIscTest& aChannel) {
	_LIT8(KReadParams, "\x00\x00\x6c\x02\x06\x00\x00\x07\x06\x14\x01\x00");
	if (aChannel.Send(KReadParams) != KErrPermissionDenied)
		return 12;
	_LIT8(KWriteParams, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x07\x12\x00\x01\x0b\x08\x01\xff\x00\x00\x00\x00");
	if (aChannel.Send(KWriteParams) != KErrPermissionDenied)
		return 13;
	_LIT8(KInfo, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\xbc\x01\x00");
	_LIT8(KCapacity, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\xbd\x01\x01\x14\x00\x00\x00");
	if (aChannel.Exchange(KInfo, KCapacity) != KErrNone)
		return 1;

	if (CheckRecord(aChannel, 1, KDeliver) != KErrNone)
		return 2;
	if (CheckRecord(aChannel, 2, KSubmit) != KErrNone)
		return 3;
	if (CheckRecord(aChannel, 3, KReport) != KErrNone)
		return 4;
	_LIT8(KMalformed, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\xbd\x02\x45\x04\x00\x00\x00");
	if (CheckRecord(aChannel, 4, KMalformed) != KErrNone)
		return 5;
	if (CheckRecord(aChannel, 5, KEmpty) != KErrNone)
		return 6;
	TBuf8<16> invalid(KMalformed);
	for (TUint8 slot = 6; slot <= 11; ++slot) {
		invalid[12] = slot;
		if (CheckRecord(aChannel, slot, invalid))
			return 14;
	}
	_LIT8(KLast, "\x00\x6c\x00\x09\xc2\x00\x07\x00\x0e\xbd\x02\x01\x14\x05\x00\x01"
		"\x01\x60\x00\xb8\x01\x07\x00\x04\x00\x00\x00\x03"
		"\x01\x64\x00\x0c\x01\x00\x00\x04\x04\x91\x65\x87"
		"\x01\x64\x00\x0c\x02\x00\x00\x01\x00\x00\x00\x00"
		"\x01\x65\x00\x94\x00\x00\x8c\x8c");
	TBuf8<200> last(KLast);
	last.AppendFill(0xAB, 140);
	if (CheckRecord(aChannel, 20, last) != KErrNone)
		return 7;
	_LIT8(KOutside, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\xbd\x02\x2c\x15\x00\x00\x00");
	if (CheckRecord(aChannel, 21, KOutside) != KErrNone)
		return 8;
	if (CheckRecord(aChannel, 5, KEmpty) != KErrNone)
		return 9;
	_LIT8(KDelete, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xbc\x04\x01");
	if (aChannel.Send(KDelete) != KErrPermissionDenied)
		return 10;
	_LIT8(KMark, "\x00\x00\x6c\x09\x0a\x00\x00\x07\x00\xbc\x05\x01\x01\x00\x00\x00");
	if (aChannel.Send(KMark) != KErrPermissionDenied)
		return 11;
	return CheckRecord(aChannel, 1, KDeliver);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckSms(channel);
	channel.Close();
	RDebug::Print(_L("ISI SMS regression result %d"), r);
	return r;
}
