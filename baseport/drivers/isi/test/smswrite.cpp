#include <e32debug.h>
#include "isc.h"
#include "sms.h"

static TInt WriteRecord(RIscTest& aChannel, TInt aIndex, const TDesC8& aMessage, TUint8 aStatus = 1) {
	_LIT8(KWrite, "\x00\x00\x6c\x09\x00\x00\x00\x07\x0c\xbc\x03\x00");
	_LIT8(KOk, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xbd\x03\x01");
	TBuf8<256> request(KWrite);
	request.Append(aMessage.Mid(13, 1));
	request.Append(0);
	request.Append(aMessage.Mid(14));
	request[4] = request.Length() - 6;
	request[11] = aIndex;
	TBuf8<12> result(KOk);
	result[11] = aStatus;
	return aChannel.Exchange(request, result);
}

static TInt CheckUpdates(RIscTest& aChannel) {
#ifdef TEST_FULL_SMS
	TBuf8<80> expected(KDeliver);
	for (TInt slot = 1; slot <= 20; ++slot) {
		expected[12] = slot;
		if (CheckRecord(aChannel, slot, expected))
			return 1;
	}
	if (WriteRecord(aChannel, 0, KSubmit, 0x2C) || WriteRecord(aChannel, 21, KSubmit, 0x2C))
		return 2;

	_LIT8(KRegister, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x02\x06\x01\x01\x0d\x08\x06\x06\x00\x00\x00\x00");
	_LIT8(KAccepted, "\x00\x6c\x00\x02\x06\x00\x07\x00\x02\x07\x00\x00");
	if (aChannel.Exchange(KRegister, KAccepted))
		return 3;
	_LIT8(KDelete, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xbc\x04\x14");
	_LIT8(KDeleted, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xbd\x04\x01");
	expected.Copy(KEmpty);
	expected[12] = 20;
	if (aChannel.Exchange(KDelete, KDeleted) || CheckRecord(aChannel, 20, expected))
		return 4;

	_LIT8(KResume, "\x00\x00\x6c\x02\x06\x00\x00\x07\x05\x1e\x00\x00");
	_LIT8(KResumed, "\x00\x6c\x00\x02\x06\x00\x07\x00\x05\x1f\x00\x00");
	if (aChannel.Exchange(KResume, KResumed) || CheckRecord(aChannel, 20, expected))
		return 5;
	expected.Copy(KSubmit);
	expected[12] = 20;
	expected[21] = 0xFF;
	if (WriteRecord(aChannel, 20, KSubmit) || CheckRecord(aChannel, 20, expected))
		return 6;
	return KErrNone;
#elif defined(TEST_LOST_COMMAND)
	if (CheckRecord(aChannel, 1, KDeliver))
		return 1;
	if (WriteRecord(aChannel, 1, KSubmit, 0x1C))
		return 2;
	return KErrNone;
#elif defined(TEST_MISSING_SMS)
	_LIT8(KInfo, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\xbc\x01\x00");
	_LIT8(KNoStore, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\xbd\x01\x14\x00\x00\x00\x00");
	_LIT8(KNoRecord, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0e\xbd\x02\x14\x01\x00\x00\x00");
	_LIT8(KDelete, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xbc\x04\x01");
	_LIT8(KNoDelete, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xbd\x04\x14");
	_LIT8(KMark, "\x00\x00\x6c\x09\x0a\x00\x00\x07\x00\xbc\x05\x01\x01\x00\x00\x00");
	_LIT8(KNoMark, "\x00\x6c\x00\x09\x06\x00\x07\x00\x00\xbd\x05\x14");
	if (aChannel.Exchange(KInfo, KNoStore))
		return 1;
	if (CheckRecord(aChannel, 1, KNoRecord))
		return 2;
	TInt failures = 0;
	if (WriteRecord(aChannel, 1, KSubmit, 0x14))
		failures |= 4;
	if (aChannel.Exchange(KDelete, KNoDelete))
		failures |= 8;
	if (aChannel.Exchange(KMark, KNoMark))
		failures |= 16;
	if (CheckRecord(aChannel, 1, KDeliver))
		failures |= 32;
	return failures;
#else
	if (CheckRecord(aChannel, 1, KDeliver) || CheckRecord(aChannel, 2, KSubmit) ||
		CheckRecord(aChannel, 3, KReport) || CheckRecord(aChannel, 5, KEmpty)) {
		return 1;
	}
	_LIT8(KDeleteAll, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\xbc\x04\x00");
	_LIT8(KDeleted, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0b\xbd\x04\x01");
	if (aChannel.Exchange(KDeleteAll, KDeleted) != KErrNone)
		return 2;
	if (WriteRecord(aChannel, 5, KDeliver) || WriteRecord(aChannel, 6, KSubmit) || WriteRecord(aChannel, 7, KReport))
		return 3;

	TBuf8<80> expected(KDeliver);
	expected[12] = 5;
	if (CheckRecord(aChannel, 5, expected) != KErrNone)
		return 4;
	_LIT8(KMalformed, "\x00\x00\x6c\x09\x16\x00\x00\x07\x0c\xbc\x03\x05\x07\x00\x00\x01"
		"\x01\x60\x00\x0c\x11\x2a\x00\x04\x00\x00\x00\x04");
	_LIT8(KRejected, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xbd\x03\x45");
	if (aChannel.Exchange(KMalformed, KRejected) || CheckRecord(aChannel, 5, expected))
		return 5;

	TBuf8<80> duplicateSca(KReport);
	duplicateSca.Append(KReport().Right(8));
	duplicateSca[19] = duplicateSca.Length() - 16;
	duplicateSca[39] = 3;
	if (WriteRecord(aChannel, 5, duplicateSca, 0x45) || CheckRecord(aChannel, 5, expected))
		return 17;

	TBuf8<80> dated(KDeliver);
	dated[25] = 0x12;
	if (WriteRecord(aChannel, 5, dated, 0x45) || CheckRecord(aChannel, 5, expected))
		return 9;
	_LIT8(KLeapDay, "\x42\x20\x92\x32\x95\x95\x88");
	dated.Replace(24, 7, KLeapDay);
	if (WriteRecord(aChannel, 8, dated))
		return 10;
	dated[12] = 8;
	if (CheckRecord(aChannel, 8, dated))
		return 11;
	_LIT8(KMark, "\x00\x00\x6c\x09\x0a\x00\x00\x07\x00\xbc\x05\x05\x01\x00\x00\x00");
	_LIT8(KMarked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x00\xbd\x05\x01");
	expected[13] = 1;
	if (aChannel.Exchange(KMark, KMarked) || CheckRecord(aChannel, 5, expected))
		return 6;
	_LIT8(KZeroSca, "\x01\x64\x00\x0c\x02\x00\x00\x01\x00\x00\x00\x00");
	TBuf8<80> submit(KSubmit);
	submit.Replace(40, 8, KZeroSca);
	submit[19] = submit.Length() - 16;
	expected.Copy(KSubmit);
	expected[12] = 8;
	expected[21] = 0xFF;
	if (WriteRecord(aChannel, 8, submit) || CheckRecord(aChannel, 8, expected))
		return 7;
	_LIT8(KDelete, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xbc\x04\x08");
	_LIT8(KOk, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xbd\x04\x01");
	expected.Copy(KEmpty);
	expected[12] = 8;
	if (aChannel.Exchange(KDelete, KOk) || CheckRecord(aChannel, 8, expected))
		return 8;

	TBuf8<16> mark(KMark);
	mark[11] = 8;
	expected[13] = 1;
	if (aChannel.Exchange(mark, KMarked) || CheckRecord(aChannel, 8, expected))
		return 15;
	mark[12] = 0;
	if (aChannel.Exchange(mark, KMarked))
		return 16;

	mark[11] = 6;
	TBuf8<80> sent(KSubmit);
	sent[12] = 6;
	sent[13] = 5;
	sent[21] = 0xFF;
	TBuf8<16> empty(KEmpty);
	empty[12] = 6;
	mark[12] = 5;
	if (aChannel.Exchange(mark, KMarked) || CheckRecord(aChannel, 6, sent))
		return 12;
	mark[12] = 0;
	if (aChannel.Exchange(mark, KMarked) || CheckRecord(aChannel, 6, empty))
		return 13;
	mark[12] = 5;
	if (aChannel.Exchange(mark, KMarked) || CheckRecord(aChannel, 6, sent))
		return 14;

	TBuf8<80> packed(KDeliver);
	packed[22] = 0x24;
	if (WriteRecord(aChannel, 5, packed, 0x45))
		return 18;
	packed[12] = 12;
	packed[22] = 0x44;
	if (WriteRecord(aChannel, 12, packed) || CheckRecord(aChannel, 12, packed))
		return 19;
	packed[12] = 13;
	packed[22] = 0x60;
	if (WriteRecord(aChannel, 13, packed) || CheckRecord(aChannel, 13, packed))
		return 20;

	_LIT8(KAbsolute, "\x00\x6c\x00\x09\x46\x00\x07\x00\x0e\xbd\x02\x01\x0e\x05\x00\x01"
		"\x01\x60\x00\x3c\x19\x2a\x00\x04\x00\x00\x00\x04"
		"\x01\x64\x00\x0c\x01\x00\x00\x04\x04\x91\x65\x87"
		"\x01\x64\x00\x08\x02\x00\x00\x00"
		"\x01\x65\x00\x0c\x00\x00\x02\x02\x41\x42\x00\x00"
		"\x01\x66\x00\x10\x00\x00\x00\x07\x62\x21\x61\x21\x43\x65\x00\x00");
	if (WriteRecord(aChannel, 14, KAbsolute) || CheckRecord(aChannel, 14, KAbsolute))
		return 21;

	_LIT8(KEnhanced, "\x00\x6c\x00\x09\xe2\x00\x07\x00\x0e\xbd\x02\x01\x0f\x05\x00\x01"
		"\x01\x60\x00\xd8\x09\x2b\x00\x04\x00\x00\x00\x04"
		"\x01\x64\x00\x14\x01\x00\x00\x0c\x14\x91\x21\x43\x65\x87\x09\x21\x43\x65\x87\x09"
		"\x01\x64\x00\x14\x02\x00\x00\x0b\x0a\x91\x89\x67\x45\x23\x01\x89\x67\x45\x23\x00"
		"\x01\x65\x00\x94\x00\x00\x8c\x8c");
	_LIT8(KValidity, "\x01\x66\x00\x10\x00\x00\x00\x07\x01\x01\x00\x00\x00\x00\x00\x00");
	TBuf8<256> enhanced(KEnhanced);
	for (TInt i = 0; i < 140; ++i)
		enhanced.Append(i);
	TInt validity = enhanced.Length();
	enhanced.Append(KValidity);
	if (WriteRecord(aChannel, 15, enhanced) || CheckRecord(aChannel, 15, enhanced))
		return 22;

	enhanced[validity + 7] = 6;
	if (WriteRecord(aChannel, 15, enhanced, 0x45))
		return 23;
	enhanced[validity + 7] = 7;
	enhanced[55] = 12;
	enhanced[56] = 11;
	if (WriteRecord(aChannel, 15, enhanced, 0x45))
		return 24;
	return KErrNone;
#endif
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckUpdates(channel);
	channel.Close();
	RDebug::Print(_L("ISI SMS write regression result %d"), r);
	return r;
}
