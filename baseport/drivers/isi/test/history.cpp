#include <e32debug.h>
#include "isc.h"
#include "sms.h"
#include "../simhistory.h"

class RHistoryProbe : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(KSimHistoryDevice, TVersion(), KNullUnit, NULL, NULL);
	}
};

static TInt ReadState(RIscTest& aChannel, TUint8& aState, TUint8& aOwned, TUint8& aComparison) {
	_LIT8(KSecurity, "\x00\x00\x6c\x08\x06\x00\x00\x07\x0a\x11\x00\x00");
	_LIT8(KSecurityReply, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0a\x12");
	_LIT8(KCompare, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0d\x3b\xfa\x00");
	_LIT8(KComparison, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0d\x3c\xfa");
	TBuf8<12> reply;
	if (aChannel.Send(KSecurity) || aChannel.ReceiveFrame(reply) || reply.Length() != 12 || reply.Left(10) != KSecurityReply)
		return 1;
	aState = reply[10];
	aOwned = reply[11];
	reply.Zero();
	if (aChannel.Send(KCompare) || aChannel.ReceiveFrame(reply) || reply.Length() != 12 || reply.Left(11) != KComparison)
		return 2;
	aComparison = reply[11];
	return KErrNone;
}

static TInt CheckHistory(RIscTest& aChannel) {
	TUint8 state, owned, comparison;
	TInt r = ReadState(aChannel, state, owned, comparison);
	if (r != KErrNone)
		return r;
	if (state == 2) {
		if (owned != 0x13 || comparison != 0x2B)
			return 3;
		_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x02" "1234");
		_LIT8(KOk, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
		TBuf8<33> request(KVerify);
		request.AppendFill(0, request.MaxLength() - request.Length());
		if (aChannel.Exchange(request, KOk))
			return 4;
		r = ReadState(aChannel, state, owned, comparison);
		if (r != KErrNone)
			return r;
	}
	if (state != 5)
		return 5;
	if (comparison != 6) {
		_LIT8(KRead, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\x1d\x2d\x00");
		_LIT8(KPrefix, "\x00\x6c\x00\x09\x0f\x00\x07\x00\x0b\x1e\x2d\x01");
		_LIT8(KEven, "\x07\x01\x10\x10\x10\x32\x54\xf6\xff");
		_LIT8(KOdd, "\x07\x09\x10\x10\x10\x32\x54\x76\xff");
		TBuf8<21> reply;
		if (aChannel.Send(KRead) || aChannel.ReceiveFrame(reply) || reply.Length() != 21 || reply.Left(12) != KPrefix)
			return 8;
		_LIT8(KNameRequest, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\x21\x2c\x00");
		if (reply.Mid(12) == KEven) {
			_LIT8(KName, "\x00\x6c\x00\x09\x2a\x00\x07\x00\x0e\x22\x2c\x01"
				"\x00\x53\x00\x69\x00\x6d\x00\x62\x00\x61"
				"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
				"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x01");
			if (aChannel.Exchange(KNameRequest, KName) || CheckRecord(aChannel, 1, KDeliver))
				return 9;
			RDebug::Print(_L("SIM identity even"));
		} else if (reply.Mid(12) == KOdd) {
			_LIT8(KNoName, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0e\x22\x2c\x24");
			TBuf8<16> empty(KEmpty);
			empty[12] = 1;
			if (aChannel.Exchange(KNameRequest, KNoName) || CheckRecord(aChannel, 1, empty))
				return 10;
			RDebug::Print(_L("SIM identity odd"));
		}
	}

	TFindProcess find(_L("simstore.exe*"));
	TFullName name;
	if (find.Next(name) == KErrNone) {
		RProcess store;
		r = store.Open(find);
		if (r == KErrNone) {
			TRequestStatus exit;
			store.Logon(exit);
			User::WaitForRequest(exit);
			store.Close();
			if (exit.Int() != KErrNone)
				return 7;
		} else if (r != KErrNotFound) {
			return r;
		}
	}
	RDebug::Print(_L("SIM history reply %02x %02x"), owned, comparison);
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RHistoryProbe probe;
	TInt r = probe.Open();
	probe.Close();
	if (r == KErrPermissionDenied) {
		RIscTest channel;
		r = channel.Open(7);
		if (r == KErrNone)
			r = CheckHistory(channel);
		channel.Close();
	} else {
		r = 6;
	}
	RDebug::Print(_L("ISI history regression result %d"), r);
	return r;
}
