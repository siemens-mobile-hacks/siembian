#include <e32debug.h>
#include "isc.h"
#include "spn.h"
#include "../emergency.h"
#include "../simcsp.h"

static TInt CheckCsp() {
	_LIT8(KFile, "\xc0\x95\x01\x88\x02\x40\x03\x80\x04\x20\x05\x42\x06\x80\x07\x80\x08\xa1\xd5\xff");
	_LIT8(KExpected, "\x01\x00\x00\x00"
		"\x01\x00\x00\x00\x01\x00\x00\x00"
		"\x00\x00\x00\x01\x00\x00\x00\x00"
		"\x00\x00\x01\x00\x01\x00\x00\x00"
		"\x01\x00\x00\x00\x00\x01\x00\x00"
		"\x01\x00\x00\x00\x00\x00\x00\x01"
		"\x01\x00\x00\x00\x01\x01\x00\x00"
		"\x01\x00\x01\x00\x01\x00\x00\x01"
		"\x00\x00\x00\x00");
	TBuf8<KIsiCspSize> fields;
	if (!AppendIsiCsp(KFile, fields) || fields != KExpected)
		return 12;
	fields.Zero();
	if (AppendIsiCsp(KFile().Left(3), fields) || fields.Length())
		return 13;
	return KErrNone;
}

static TInt CheckSim(RIscTest& aChannel) {
	_LIT8(KRegister, "\x00\x00\x6c\x09\x0e\x00\x00\x07\x06\xe4\x01\x04\x22\x00\x24\x00\x03\x00\x23\x00");
	_LIT8(KNotRegistered, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\xe5\x01\x1c");
	if (aChannel.Exchange(KRegister, KNotRegistered))
		return 93;
	_LIT8(KMissingCount, "\x00\x00\x6c\x09\x05\x00\x00\x07\x08\xe4\x01");
	_LIT8(KInvalidRequest, "\x00\x6c\x00\x09\x06\x00\x07\x00\x08\xe5\x01\xfa");
	if (aChannel.Exchange(KMissingCount, KInvalidRequest))
		return 94;
	_LIT8(KMissingService, "\x00\x00\x6c\x09\x04\x00\x00\x07\x09\xe4");
	_LIT8(KInvalidService, "\x00\x6c\x00\x09\x06\x00\x07\x00\x09\xe5\xfa\xfa");
	if (aChannel.Exchange(KMissingService, KInvalidService))
		return 95;
	_LIT8(KUnregister, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xe4\x02\x00");
	_LIT8(KUnregisterFailed, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xe5\x02\x1c");
	if (aChannel.Exchange(KUnregister, KUnregisterFailed))
		return 96;
	_LIT8(KShortUnregister, "\x00\x00\x6c\x09\x05\x00\x00\x07\x0b\xe4\x02");
	_LIT8(KInvalidUnregister, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0b\xe5\x02\xfa");
	if (aChannel.Exchange(KShortUnregister, KInvalidUnregister))
		return 97;

	_LIT8(KDecision, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0c\xe4\x03\x00");
	_LIT8(KReceived, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xe5\x03\x01");
	TBuf8<12> decision(KDecision);
	TBuf8<12> received(KReceived);
	for (TUint8 service = 3; service <= 7; ++service) {
		decision[10] = service;
		received[10] = service;
		received[11] = service == 7 ? 0xFA : 0x01;
		if (aChannel.Exchange(decision, received))
			return 98;
	}
	_LIT8(KShortDecision, "\x00\x00\x6c\x09\x05\x00\x00\x07\x0d\xe4\x03");
	_LIT8(KInvalidDecision, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0d\xe5\x03\xfa");
	if (aChannel.Exchange(KShortDecision, KInvalidDecision))
		return 99;

	_LIT8(KQuery, "\x00\x00\x6c\x09\x06\x00\x00\x07\x06\x13\x11\x00");
	_LIT8(KTable, "\x00\x6c\x00\x09\x12\x00\x07\x00\x06\x14\x11\x01"
		"\xff\x3f\xff\x0f\x00\x00\x30\x00\x00\x00\x00\x00");
	if (aChannel.Exchange(KQuery, KTable))
		return 80;

	_LIT8(KReply, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\x14\x00\x00");
	static const TUint8 KSelectors[][2] = {
		{0x07, 0x01}, {0x1B, 0x01}, {0x1D, 0x01}, {0x24, 0x50}, {0x25, 0x01},
		{0x34, 0x01}, {0x38, 0x50}, {0x71, 0x01}, {0x74, 0x50}, {0xFF, 0xFA}
	};
	TBuf8<12> query(KQuery);
	TBuf8<12> reply(KReply);
	for (TUint i = 0; i < sizeof(KSelectors) / sizeof(KSelectors[0]); ++i) {
		query[10] = KSelectors[i][0];
		reply[10] = KSelectors[i][0];
		reply[11] = KSelectors[i][1];
		if (aChannel.Exchange(query, reply))
			return 73;
	}

	_LIT8(KReadAdn, "\x00\x00\x6c\x09\x16\x00\x00\x07\x01\xdc\x0f\x02\x00\xfe\x00\x08\x00\xc8\x00\x01"
		"\x00\xe4\x00\x08\x01\x00\x00\xc8");
	if (aChannel.Send(KReadAdn) != KErrPermissionDenied)
		return 41;

	_LIT8(KReadSms, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\xbc\x02\x01");
	if (aChannel.Send(KReadSms) != KErrPermissionDenied)
		return 20;

	_LIT8(KCodes, "\xff\xff\xff\x54\xf6\xff\x21\x43\x65\xff\xff");
	_LIT8(KAddress, "\x00\x31\x00\x32\x00\x33\x00\x34\x00\x35\x00\x36");
	if (MatchEmergencyNumbers(KAddress, KCodes) != 6)
		return 17;
	_LIT8(KCheck, "\x00\x00\x6c\x01\x12\x00\x00\x07\x06\x28\x00\x01\x03\x0c\x00\x00\x00\x02\x00\x30\x00\x38\x00\x00");
	_LIT8(KNoMatch, "\x00\x6c\x00\x01\x06\x00\x07\x00\x06\x29\x00\x00");
	if (aChannel.Exchange(KCheck, KNoMatch) != KErrNone)
		return 18;
	TBuf8<24> malformed(KCheck);
	malformed[17] = 4;
	_LIT8(KRejected, "\x00\x6c\x00\x01\x0a\x00\x07\x00\x06\xf0\x01\x28\x00\x00\x00\x00");
	if (aChannel.Exchange(malformed, KRejected) != KErrNone)
		return 19;

	_LIT8(KPinStatus, "\x00\x00\x6c\x09\x06\x00\x00\x07\x07\x09\x97\x00");
	_LIT8(KPinReply, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x20");
	if (aChannel.Exchange(KPinStatus, KPinReply))
		return 81;
	_LIT8(KCard, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xc0\x00\x00");
	_LIT8(KPresent, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0a\xc1\x00\x01\x01\x00\x00\x00");
	if (aChannel.Exchange(KCard, KPresent) != KErrNone)
		return 1;

	_LIT8(KReadImsi, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\x1d\x2d\x00");
	_LIT8(KImsi, "\x00\x6c\x00\x09\x0f\x00\x07\x00\x0b\x1e\x2d\x01\x08\x09\x10\x10\x10\x32\x54\x76\x98");
	if (aChannel.Exchange(KReadImsi, KImsi) != KErrNone)
		return 2;

	_LIT8(KReadFile, "\x00\x00\x6c\x09\x14\x00\x00\x07\x0c\xba\x64\x00\xff\xff\x00\x00\x3f\x00\x7f\x20\x6f\x38\x00\x00\x00\x00");
	_LIT8(KServices, "\x00\x6c\x00\x09\x14\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x0a\xff\x3f\xff\x0f\x00\x00\x30\x03\x00\x0c");
	TBuf8<26> request(KReadFile);
	if (aChannel.Exchange(request, KServices) != KErrNone)
		return 3;
	request[12] = 0;
	request[13] = 3;
	request[25] = 6;
	_LIT8(KSlice, "\x00\x6c\x00\x09\x0d\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x03\x30\x03\x00");
	if (aChannel.Exchange(request, KSlice))
		return 69;
	request[23] = 1;
	if (aChannel.Exchange(request, KSlice))
		return 78;
	request[23] = 0;
	request[12] = 0xFF;
	request[13] = 0xFF;
	_LIT8(KTail, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x04\x30\x03\x00\x0c");
	if (aChannel.Exchange(request, KTail))
		return 70;
	request[25] = 0;
	request[21] = 0x05;
	_LIT8(KLanguages, "\x00\x6c\x00\x09\x11\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x07\xff\xff\xff\xff\xff\xff\xff");
	if (aChannel.Exchange(request, KLanguages) != KErrNone)
		return 4;
	request[21] = 0x46;
	_LIT8(KMissingFile, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0c\xbb\x64\x45\x00\x00\x00\x00");
	_LIT8(KDataUnavailable, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0c\xbb\x64\x24\x00\x00\x00\x00");
#ifdef TEST_INVALID_FILES
	const TDesC8& expectedFileError = KDataUnavailable;
#else
	const TDesC8& expectedFileError = KMissingFile;
#endif
	if (aChannel.Exchange(request, expectedFileError))
		return 5;
	request[21] = 0x15;
	if (aChannel.Exchange(request, KMissingFile))
		return 15;
	request[21] = 0x48;
	if (aChannel.Exchange(request, expectedFileError))
		return 68;
	request[21] = 0x07;
	if (aChannel.Exchange(request, KMissingFile))
		return 6;
	request[21] = 0x38;
	request[12] = 0;
	request[13] = 2;
	request[25] = 9;
	_LIT8(KLastByte, "\x00\x6c\x00\x09\x0b\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x01\x0c");
	if (aChannel.Exchange(request, KLastByte))
		return 71;
	request[25] = 10;
	_LIT8(KEnd, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x00");
	if (aChannel.Exchange(request, KEnd))
		return 77;
	request[24] = 1;
	request[25] = 0;
	if (aChannel.Exchange(request, KDataUnavailable))
		return 72;
	_LIT8(KTruncated, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0c\xf0\x01\xba\x00\x00\x00\x00");
	if (aChannel.Exchange(request.Left(21), KTruncated) != KErrNone)
		return 7;

	_LIT8(KUpdateWaiting, "\x00\x00\x6c\x09\x12\x00\x00\x07\x0f\x2b\x01\x01"
		"\x01\xa4\x00\x0c\x01\x00\x00\x00\x05\x05\x05\x05");
	if (aChannel.Send(KUpdateWaiting) != KErrPermissionDenied)
		return 43;
	_LIT8(KWaiting, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0f\x2b\x02\x00");
	_LIT8(KNoWaiting, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0f\x2c\x02\x1c\x00\x00\x00\x00");
	if (aChannel.Exchange(KWaiting, KNoWaiting))
		return 41;
	_LIT8(KForwarding, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\x2d\x04\x00");
	_LIT8(KNoForwarding, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\x2e\x04\x1c\x00\x00\x00\x00");
	if (aChannel.Exchange(KForwarding, KNoForwarding))
		return 42;

	_LIT8(KOperator, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\x33\x3e\x00");
	_LIT8(KNoOperator, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0e\x34\x3e\x24");
	if (aChannel.Exchange(KOperator, KNoOperator))
		return 76;
	_LIT8(KBadOperator, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\xf0\x01\x33\x00\x00\x00\x00");
	TBuf8<12> badOperator(KOperator);
	badOperator[11] = 1;
	if (aChannel.Exchange(badOperator, KBadOperator))
		return 74;
	if (aChannel.Exchange(KProviderNameRequest, KNoProviderName))
		return 75;
	_LIT8(KDynamicFlags, "\x00\x00\x6c\x09\x06\x00\x00\x07\x06\x29\x35\x00");
	_LIT8(KNoDynamicFlags, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\x2a\x35\x24");
	if (aChannel.Exchange(KDynamicFlags, KNoDynamicFlags) != KErrNone)
		return 8;
	_LIT8(KShortFlags, "\x00\x00\x6c\x09\x05\x00\x00\x07\x06\x29\x35");
	_LIT8(KBadFlags, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x06\xf0\x01\x29\x00\x00\x00\x00");
	if (aChannel.Exchange(KShortFlags, KBadFlags) != KErrNone)
		return 9;

	_LIT8(KQueryPin, "\x00\x00\x6c\x08\x06\x00\x00\x07\x07\x01\x02\x04");
	_LIT8(KPinState, "\x00\x6c\x00\x08\x06\x00\x07\x00\x07\x02\x00\x00");
	if (aChannel.Exchange(KQueryPin, KPinState) != KErrNone)
		return 10;
	_LIT8(KQueryLock, "\x00\x00\x6c\x08\x11\x00\x00\x07\x07\x01\x06\x04\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00");
	_LIT8(KUnknownLock, "\x00\x6c\x00\x08\x06\x00\x07\x00\x07\x03\xff\x00");
	if (aChannel.Exchange(KQueryLock, KUnknownLock) != KErrNone)
		return 11;

	_LIT8(KCsp, "\x00\x00\x6c\x09\x07\x00\x00\x07\x06\x31\x3b\x00\x00");
	_LIT8(KNoCsp, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\x32\x3b\x24");
	if (aChannel.Exchange(KCsp, KNoCsp) != KErrNone)
		return 14;

	_LIT8(KHome, "\x00\x00\x6c\x09\x06\x00\x00\x07\x04\x19\x2f\x00");
	_LIT8(KHomeReply, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x04\x1a\x2f\x01\x00\xf1\x10\x00");
	if (aChannel.Exchange(KHome, KHomeReply) != KErrNone)
		return 16;

	_LIT8(KRegistration, "\x00\x00\x6c\x0a\x04\x00\x00\x07\x00\x00");
	_LIT8(KNoService, "\x00\x6c\x00\x0a\x26\x00\x07\x00\x00\x01\x00\x02\x00\x08\x05\x02\x00\x00\x00\x00"
		"\x09\x18\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00");
	return aChannel.Exchange(KRegistration, KNoService);
}

static TInt CheckReady(RIscTest& aPhone, RIscTest& aDos) {
	_LIT8(KIndications, "\x09\xef");
	_LIT8(KCard, "\x00\x00\x6c\x09\x06\x00\x00\x18\x0a\xc0\x00\x00");
	_LIT8(KPresent, "\x00\x6c\x00\x09\x0a\x00\x18\x00\x0a\xc1\x00\x01\x01\x00\x00\x00");
	_LIT8(KDosReady, "\x00\x6c\x00\x09\x09\x00\x18\x00\x00\xef\x0d\x0b\x08\x00\x00");
	_LIT8(KPhoneReady, "\x00\x6c\x00\x09\x09\x00\x07\x00\x00\xef\x0d\x0b\x08\x00\x00");
	_LIT8(KPin, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\xc0\x01\x00");
	_LIT8(KPinState, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0b\xc1\x01\x01");
	_LIT8(KIncomplete, "\x72\x01\x72");
	if (aPhone.Subscribe(KIncomplete) != KErrArgument)
		return 89;
	TBuf8<510> subscriptions;
	for (TInt resource = 0x70; resource <= 0x71; ++resource) {
		subscriptions.Zero();
		for (TInt message = 0; message < 255; ++message) {
			subscriptions.Append(resource);
			subscriptions.Append(message);
		}
		if (aPhone.Subscribe(subscriptions))
			return 90;
	}
	_LIT8(KOverflow, "\x72\x01\x72\x02\x72\x03");
	if (aPhone.Subscribe(KOverflow) != KErrOverflow)
		return 91;
	if (aDos.Open(24) || aDos.Subscribe(KIndications) || aPhone.Subscribe(KIndications))
		return 60;
	if (aDos.Exchange(KCard, KPresent) || aDos.Receive(KDosReady) || aPhone.Receive(KPhoneReady))
		return 61;
	if (aDos.Exchange(KCard, KPresent) || aPhone.Exchange(KPin, KPinState))
		return 62;
	if (aDos.Subscribe(KIndications) || aDos.Exchange(KCard, KPresent))
		return 63;
	if (aPhone.DoControl(15, NULL) || aPhone.Subscribe(KIndications) != KErrNotReady)
		return 67;
	aPhone.Close();
	if (aPhone.Open(7) || aPhone.Subscribe(KIndications))
		return 64;
	if (aDos.Exchange(KCard, KPresent) || aPhone.Receive(KPhoneReady))
		return 65;
	if (aDos.Exchange(KCard, KPresent) || aPhone.Exchange(KPin, KPinState))
		return 66;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = CheckCsp();
	if (r == KErrNone)
		r = channel.Open(7);
	if (r == KErrNone)
		r = CheckSim(channel);
	RIscTest dos;
	if (r == KErrNone)
		r = CheckReady(channel, dos);
	dos.Close();
	channel.Close();
	RDebug::Print(_L("ISI SIM regression result %d"), r);
	return r;
}
