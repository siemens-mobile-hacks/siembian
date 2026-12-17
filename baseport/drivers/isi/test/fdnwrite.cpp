#include <e32debug.h>
#include "isc.h"

static TInt CheckFdnWrites(RIscTest& aChannel) {
	_LIT8(KCreate, "\x00\x00\x6c\x09\x22\x00\x00\x07\x01\xdc\x10\x01"
		"\x00\xde\x00\x18\x00\x00\x02\x06\x00\x41\x00\x00"
		"\x00\x35\x00\x35\x00\x35\x00\x30\x00\x31\x00\x00\x00\x00\x00\x00");
	_LIT8(KDenied, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x10\x00\x00\x00");
	if (aChannel.Exchange(KCreate, KDenied))
		return 1;
	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x04" "1234");
	_LIT8(KVerified, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	TBuf8<33> verify;
	verify.FillZ(33);
	verify.Replace(0, KVerify().Length(), KVerify);
	_LIT8(KWritten, "\x00\x6c\x00\x09\x16\x00\x07\x00\x01\xdd\x10\x02"
		"\x00\xfe\x00\x08\x00\xde\x00\x03\x00\xfb\x00\x08\x01\x00\x00\x00");
	if (aChannel.Exchange(verify, KVerified) || aChannel.Exchange(KCreate, KWritten))
		return 2;
	_LIT8(KDelete, "\x00\x00\x6c\x09\x12\x00\x00\x07\x01\xdc\x10\x01\x00\xdc\x00\x08\x00\xde\x00\x01\x00\x00\x00\x00");
	_LIT8(KEnable, "\x00\x00\x6c\x09\x12\x00\x00\x07\x01\xdc\x10\x01\x00\xdf\x00\x08\x19\x00\x00\x00\x00\x00\x00\x00");
	if (aChannel.Exchange(KEnable, KDenied))
		return 3;

	_LIT8(KReplace, "\x00\x00\x6c\x09\x42\x00\x00\x07\x01\xdc\x10\x01"
		"\x00\xde\x00\x3c\x00\x03\x02\x17\x00\x41\x00\x00");
	_LIT8(KNumber, "12345678901234567890?2");
	TBuf8<72> change(KReplace);
	for (TInt i = 0; i < KNumber().Length(); ++i) {
		change.Append(0);
		change.Append(KNumber()[i]);
	}
	change.AppendFill(0, 4);
	if (aChannel.Exchange(change, KWritten))
		return 4;
	aChannel.Close();
	if (aChannel.Open(7) || aChannel.Exchange(KDelete, KDenied))
		return 6;
	_LIT8(KDeleted, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x01\xdd\x10\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	if (aChannel.Exchange(verify, KVerified) || aChannel.Exchange(KDelete, KDeleted))
		return 5;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckFdnWrites(channel);
	channel.Close();
	RDebug::Print(_L("ISI FDN write regression result %d"), r);
	return r;
}
