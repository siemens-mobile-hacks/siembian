#include <e32debug.h>
#include "isc.h"

static TInt CheckRecovery(RIscTest& aChannel) {
	_LIT8(KIndications, "\x08\x10\x09\xef");
	if (aChannel.Subscribe(KIndications))
		return 1;
	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x03" "12345678");
	_LIT8(KReplacement, "2468");
	_LIT8(KInvalid, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x09\x03\x01");
	TBuf8<33> request;
	request.FillZ(request.MaxLength());
	request.Replace(0, KVerify().Length(), KVerify);
	request.Replace(22, 3, KReplacement().Left(3));
	if (aChannel.Exchange(request, KInvalid))
		return 2;
	request[25] = '8';
	request[18] = 0;
	if (aChannel.Exchange(request, KInvalid))
		return 3;
	_LIT8(KRead, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\x1d\x2d\x00");
	_LIT8(KLocked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0b\x1e\x2d\x22");
	if (aChannel.Exchange(KRead, KLocked))
		return 4;
	request[18] = '8';
	_LIT8(KOk, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	if (aChannel.Exchange(request, KOk))
		return 5;
	_LIT8(KSecurityReady, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x05\x13\x00\x00\x00\x00");
	_LIT8(KSimReady, "\x00\x6c\x00\x09\x09\x00\x07\x00\x00\xef\x0d\x0b\x08\x00\x00");
	if (aChannel.Receive(KSecurityReady) || aChannel.Receive(KSimReady))
		return 6;
	_LIT8(KImsi, "\x00\x6c\x00\x09\x0f\x00\x07\x00\x0b\x1e\x2d\x01\x08\x09\x10\x10\x10\x32\x54\x76\x98");
	return aChannel.Exchange(KRead, KImsi);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckRecovery(channel);
	channel.Close();
	RDebug::Print(_L("ISI SIM recovery regression result %d"), r);
	return r;
}
