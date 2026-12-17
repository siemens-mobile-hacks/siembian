#include <e32debug.h>
#include "isc.h"
#include "spn.h"
#ifdef TEST_TRANSPORT
#include "sms.h"
#endif

static TInt CheckRefresh(RIscTest& aChannel) {
#ifdef TEST_REFRESH_PIN
	_LIT8(KPinStatus, "\x00\x00\x6c\x09\x06\x00\x00\x07\x07\x09\x97\x00");
	_LIT8(KLocked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x02");
	_LIT8(KUnlocked, "\x00\x6c\x00\x09\x06\x00\x07\x00\x07\x0a\x97\x20");
	_LIT8(KVerify, "\x00\x00\x6c\x08\x1b\x00\x00\x07\x0c\x07\x02" "1234");
	_LIT8(KOk, "\x00\x6c\x00\x08\x06\x00\x07\x00\x0c\x08\x00\x00");
	TBuf8<33> verify;
	verify.FillZ(33);
	verify.Replace(0, KVerify().Length(), KVerify);
	if (aChannel.Exchange(KPinStatus, KLocked) || aChannel.Exchange(verify, KOk))
		return 15;
#endif
#ifdef TEST_REFRESH_FAILURE
	_LIT8(KLine, "\x00\x00\x6c\x09\x06\x00\x00\x07\x2c\x29\x35\x00");
	_LIT8(KAuxiliary, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x2c\x2a\x35\x01\x00\x00\x00\x00");
	if (aChannel.Exchange(KLine, KAuxiliary))
		return 78;
#endif
	_LIT8(KIndications, "\x08\x10\x09\xef");
	_LIT8(KCard, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0a\xc0\x00\x00");
	_LIT8(KPresent, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0a\xc1\x00\x01\x01\x00\x00\x00");
	_LIT8(KReady, "\x00\x6c\x00\x09\x09\x00\x07\x00\x00\xef\x0d\x0b\x08\x00\x00");
	if (aChannel.Subscribe(KIndications) || aChannel.Exchange(KCard, KPresent) || aChannel.Receive(KReady))
		return 26;
	_LIT8(KParameters, "\x00\x00\x6c\x09\x06\x00\x00\x07\x10\x62\x4c\x00");
	_LIT8(KNoParameters, "\x00\x6c\x00\x09\x06\x00\x07\x00\x10\x63\x4c\x24");
	_LIT8(KCache, "\x00\x00\x6c\x09\x07\x00\x00\x07\x11\x62\x4d\x01\x01");
	_LIT8(KNoCache, "\x00\x6c\x00\x09\x06\x00\x07\x00\x11\x63\x4d\x24");
	if (aChannel.Exchange(KParameters, KNoParameters) || aChannel.Exchange(KCache, KNoCache))
		return 17;
	_LIT8(KRead, "\x00\x00\x6c\x09\x14\x00\x00\x07\x0c\xba\x64\x00\xff\xff\x00\x00\x3f\x00\x7f\x20\x6f\x05\x00\x00\x00\x00");
	_LIT8(KOriginal, "\x00\x6c\x00\x09\x11\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x07\xff\xff\xff\xff\xff\xff\xff");
	if (aChannel.Exchange(KRead, KOriginal))
		return 1;
	_LIT8(KToolkit, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x02\x06\x01\x01\x0d\x08\x07\x00\x00\x00\x00\x00");
	_LIT8(KAccepted, "\x00\x6c\x00\x02\x06\x00\x07\x00\x02\x07\x00\x00");
	_LIT8(KEnable, "\x00\x00\x6c\x02\x06\x00\x00\x07\xc6\x25\x00\x55");
	_LIT8(KEnabled, "\x00\x6c\x00\x02\x06\x00\x07\x00\xc6\x26\x00\x00");
	if (aChannel.Exchange(KToolkit, KAccepted) || aChannel.Exchange(KEnable, KEnabled))
		return 2;
	_LIT8(KMenu, "\x00\x6c\x00\x5a\x62\x00\x07\x00\x01\x10\x00\x00\x00\x58"
		"\xd0\x54\x81\x03\x01\x25\x00\x82\x02\x81\x82\x85\x0b" "Virtual SIM" "\x8f\x05\x01" "Info"
		"\x8f\x08\x02" "Refresh" "\x8f\x0d\x03" "Init + files" "\x8f\x05\x04" "Init"
		"\x8f\x0d\x05" "Full refresh" "\x8f\x06\x06" "Reset" "\x90\x00\x00\x00");
	_LIT8(KResponse, "\x00\x00\x6c\x5a\x16\x00\x00\x07\x01\x11\x01\x00\x00\x0c"
		"\x81\x03\x01\x25\x00\x02\x02\x82\x81\x03\x01\x00\x00\x00");
	_LIT8(KDone, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\x01\x13\x00\x00\x90\x00\x00\x00");
	TBuf8<104> menu;
	if (aChannel.ReceiveFrame(menu) || menu != KMenu || aChannel.Exchange(KResponse, KDone))
		return 3;
#ifdef TEST_TRANSPORT
	_LIT8(KErase, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0b\xbc\x04\x00");
	_LIT8(KPartial, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0b\xbd\x04\x1c");
	TBuf8<12> erase(KErase);
	TBuf8<12> result(KPartial);
#ifdef TEST_SINGLE_SMS
	erase[11] = 1;
#if !defined(TEST_REFRESH_PIN) && !defined(TEST_TRANSPORT_ABSENT) && !defined(TEST_LOST_COMMAND)
	result[11] = 1;
#endif
#endif
	if (CheckRecord(aChannel, 1, KDeliver) || aChannel.Exchange(erase, result))
		return 43;
#ifdef TEST_TRANSPORT_ABSENT
	_LIT8(KAbsentState, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x05\x13\x00\x00\x00\x00");
	_LIT8(KAbsentCard, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xc1\x00\x06");
	if (aChannel.Receive(KAbsentState) || aChannel.Exchange(KCard, KAbsentCard))
		return 44;
	return KErrNone;
#else
#ifdef TEST_REFRESH_PIN
	_LIT8(KNeedPin, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x01\x02\x00\x00\x00\x00");
	_LIT8(KStartup, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x05\x13\x00\x00\x00\x00");
	if (aChannel.Receive(KNeedPin) || aChannel.Exchange(KPinStatus, KLocked) ||
		aChannel.Exchange(verify, KOk) || aChannel.Receive(KStartup))
		return 45;
#endif
	TBuf8<104> restarted(KMenu);
	restarted[8] = 2;
	if (aChannel.Receive(KReady) || aChannel.ReceiveFrame(menu) || menu != restarted)
		return 46;
	TBuf8<28> ack(KResponse);
	TBuf8<16> accepted(KDone);
	ack[8] = ack[10] = accepted[8] = 2;
	if (aChannel.Exchange(ack, accepted) || aChannel.Exchange(KCard, KPresent))
		return 47;
#ifdef TEST_LOST_COMMAND
	if (CheckRecord(aChannel, 1, KDeliver) || CheckRecord(aChannel, 2, KSubmit))
		return 49;
#else
	TBuf8<16> empty(KEmpty);
	empty[12] = 1;
	if (CheckRecord(aChannel, 1, empty) || CheckRecord(aChannel, 2, KSubmit))
		return 48;
#endif
	return KErrNone;
#endif
#endif
	_LIT8(KSelection, "\x00\x00\x6c\x5a\x12\x00\x00\x07\xc7\x12\x00\x09\xd3\x07\x82\x02\x01\x81\x90\x01\x02\x00\x00\x00");
	_LIT8(KSelected, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\xc7\x13\x00\x00\x90\x00\x00\x00");
#ifdef TEST_REFRESH_MULTIPLE
	_LIT8(KRefresh, "\x00\x6c\x00\x5a\x26\x00\x07\x00\x02\x10\x00\x00\x00\x1c"
		"\xd0\x18\x81\x03\x02\x01\x01\x82\x02\x81\x82\x92\x0d\x02"
		"\x3f\x00\x7f\x20\x6f\x05\x3f\x00\x7f\x20\x6f\x46\x90\x00\x00\x00");
	_LIT8(KFiles, "\x00\x00\x6c\x09\x2a\x00\x00\x07\x0d\xe2\x01\x00\x00\x00\x00\x02"
		"\x01\x93\x00\x10\x00\x00\x00\x06\x3f\x00\x7f\x20\x6f\x05\x00\x00"
		"\x01\x93\x00\x10\x00\x00\x00\x06\x3f\x00\x7f\x20\x6f\x46\x00\x00");
	TBuf8<26> readProvider(KRead);
	readProvider[21] = 0x46;
	_LIT8(KProvider, "\x00\x6c\x00\x09\x1b\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x11"
		"\x03" "Simba" "\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff");
	TBuf8<33> provider(KProvider);
	if (aChannel.Exchange(readProvider, provider))
		return 9;
	_LIT8(KName, "\x00\x6c\x00\x09\x2a\x00\x07\x00\x0e\x22\x2c\x01"
		"\x00\x53\x00\x69\x00\x6d\x00\x62\x00\x61"
		"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
		"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x01");
	TBuf8<48> name(KName);
	if (aChannel.Exchange(KProviderNameRequest, name))
		return 11;
	_LIT8(KOperator, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0e\x33\x3e\x00");
	_LIT8(KOperatorName, "\x00\x6c\x00\x09\x38\x00\x07\x00\x0e\x34\x3e\x01"
		"\x00\x41\x00\x42\x00\x43\x00\x44\x00\x45\x00\x46\x00\x47\x00\x48\x00\x49\x00\x4a"
		"\x00\x4b\x00\x4c\x00\x4d\x00\x4e\x00\x4f\x00\x50\x00\x51\x00\x52\x00\x53\x00\x54"
		"\x00\x55\x00\x56\x00\x57\x00\x58\x00\x00");
	_LIT8(KDisplayRequest, "\x00\x00\x6c\x09\x06\x00\x00\x07\x0f\x21\x01\x00");
	_LIT8(KNoDisplayList, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0f\x22\x01\x24");
	if (aChannel.Exchange(KDisplayRequest, KNoDisplayList))
		return 12;
#else
	if (aChannel.Exchange(KProviderNameRequest, KNoProviderName))
		return 13;
	_LIT8(KRefresh, "\x00\x6c\x00\x5a\x1e\x00\x07\x00\x02\x10\x00\x00\x00\x16"
		"\xd0\x12\x81\x03\x02\x01\x01\x82\x02\x81\x82\x92\x07\x01\x3f\x00\x7f\x20\x6f\x05\x90\x00");
	_LIT8(KFiles, "\x00\x00\x6c\x09\x1a\x00\x00\x07\x0d\xe2\x01\x00\x00\x00\x00\x01"
		"\x01\x93\x00\x10\x00\x00\x00\x06\x3f\x00\x7f\x20\x6f\x05\x00\x00");
#endif
	_LIT8(KRefreshed, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0d\xe3\x01\x01");
	_LIT8(KRejected, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x0d\xf0\x01\xe2\x00\x00\x00\x00");
	_LIT8(KInit, "\x00\x6c\x00\x5a\x16\x00\x07\x00\x02\x10\x00\x00\x00\x0d"
		"\xd0\x09\x81\x03\x02\x01\x03\x82\x02\x81\x82\x90\x00\x00");
	_LIT8(KNoFiles, "\x00\x00\x6c\x09\x0a\x00\x00\x07\x0d\xe2\x00\x00\x00\x00\x00\x00");
	struct TMode {
		TUint8 iItem;
		TUint8 iQualifier;
		TUint8 iService;
		TBool iList;
	};
	const TMode modes[] = {
		{ 2, 1, 1, ETrue },
		{ 3, 2, 2, ETrue },
		{ 4, 3, 0, EFalse },
		{ 5, 0, 3, EFalse }
	};
	TBuf8<24> selection(KSelection);
	TBuf8<28> response(KResponse);
	TBuf8<16> done(KDone);
	TBuf8<23> updated(KOriginal);
#ifdef TEST_REFRESH_READ_ERROR
	if (aChannel.Exchange(KSelection, KSelected) || aChannel.Receive(KReady))
		return 73;
	TBuf8<104> restarted(KMenu);
	restarted[8] = 2;
	response[8] = response[10] = done[8] = 2;
	if (aChannel.ReceiveFrame(menu) || menu != restarted || aChannel.Exchange(response, done))
		return 74;
	updated[16] = 1;
	if (aChannel.Exchange(KRead, updated) || aChannel.Exchange(KFiles, KRejected))
		return 75;
	TBuf8<36> next(KRefresh);
	next[8] = 3;
	if (aChannel.Exchange(KSelection, KSelected) || aChannel.Receive(next) || aChannel.Exchange(KFiles, KRefreshed))
		return 76;
	updated[16] = 0;
	response[8] = response[10] = done[8] = 3;
	response[16] = 2;
	response[17] = response[18] = 1;
	if (aChannel.Exchange(KRead, updated) || aChannel.Exchange(response, done))
		return 77;
	return KErrNone;
#endif
	response[17] = 1;
	TBuf8<12> refreshed(KRefreshed);
	for (TInt i = 0; i < 4; ++i) {
		const TMode& mode = modes[i];
		TBuf8<44> command;
		TBuf8<48> files;
		if (mode.iList) {
			command.Copy(KRefresh);
			files.Copy(KFiles);
		} else {
			command.Copy(KInit);
			files.Copy(KNoFiles);
		}
		selection[20] = mode.iItem;
		command[8] = command[18] = i + 2;
		response[8] = response[10] = response[16] = done[8] = i + 2;
		response[18] = command[20] = mode.iQualifier;
		files[10] = refreshed[10] = mode.iService;
		updated[16] = 1 - (i & 1);
		if (aChannel.Exchange(selection, KSelected) || aChannel.Receive(command))
			return 4;
		TBuf8<48> wrong(files);
		if (mode.iList)
			wrong[wrong.Length() - 3] = 0x38;
		else
			wrong[10] = mode.iQualifier;
		if (aChannel.Exchange(wrong, KRejected) || aChannel.Exchange(files.Left(files.Length() - 4), KRejected))
			return 7;
		if (aChannel.Exchange(files, refreshed))
			return 8;
		if (aChannel.Exchange(KRead, updated))
			return 5;
#ifdef TEST_REFRESH_MULTIPLE
		if (aChannel.Exchange(KOperator, KOperatorName))
			return 70;
		provider[16] = 2 + (i & 1);
		name[46] = i & 1;
		if (aChannel.Exchange(KProviderNameRequest, name))
			return 14;
		if (aChannel.Exchange(readProvider, provider))
			return 10;
#endif
#ifdef TEST_REFRESH_PIN
		if (aChannel.Exchange(KPinStatus, KUnlocked))
			return 16;
#endif
		if (aChannel.Exchange(response, done))
			return 6;
	}
	if (aChannel.Exchange(KFiles, KRejected))
		return 18;
	_LIT8(KReset, "\x00\x6c\x00\x5a\x16\x00\x07\x00\x06\x10\x00\x00\x00\x0d"
		"\xd0\x09\x81\x03\x06\x01\x04\x82\x02\x81\x82\x90\x00\x00");
	selection[20] = 6;
	if (aChannel.Exchange(selection, KSelected) || aChannel.Receive(KReset))
		return 19;
	TBuf8<16> reset(KNoFiles);
	reset[10] = refreshed[10] = 4;
#ifdef TEST_REFRESH_WRITE
	_LIT8(KWrite, "\x00\x00\x6c\x09\x42\x00\x00\x07\x12\xdc\x10\x01"
		"\x00\xc8\x00\x3c\x00\x02\x02\x17\x00\x41\x00\x00");
	_LIT8(KNumber, "+123456789012345678909");
	TBuf8<72> write(KWrite);
	for (TInt i = 0; i < KNumber().Length(); ++i) {
		write.Append(0);
		write.Append(KNumber()[i]);
	}
	while (write.Length() < write.MaxLength())
		write.Append(0);
	_LIT8(KInterrupted, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x12\xdd\x10\x01\x00\xfb\x00\x08\xfb\x00\x00\x00");
#ifdef TEST_LOST_RESPONSE
#ifndef TEST_LOST_EXTENSION
	write[17] = 1;
#endif
	if (aChannel.Exchange(write, KInterrupted))
		return 38;
	_LIT8(KInvalid, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xc1\x00\x07");
	_LIT8(KLostFile, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xbb\x64\x07");
	if (aChannel.Exchange(KCard, KInvalid) || aChannel.Exchange(KRead, KLostFile))
		return 39;
	_LIT8(KSmsInfo, "\x00\x00\x6c\x02\x06\x00\x00\x07\x06\x16\x00\x00");
	_LIT8(KSmsNotReady, "\x00\x6c\x00\x02\x06\x00\x07\x00\x06\x17\x0a\x00");
	if (aChannel.Exchange(KSmsInfo, KSmsNotReady))
		return 42;
#ifdef TEST_DETACH
	RIscTest observer;
	if (observer.Open(24) || observer.Subscribe(KIndications))
		return 71;
	aChannel.Close();
	_LIT8(KRecovered, "\x00\x6c\x00\x09\x09\x00\x18\x00\x00\xef\x0d\x0b\x08\x00\x00");
	TInt recovery = observer.Receive(KRecovered);
	observer.Close();
	if (recovery || aChannel.Open(7) || aChannel.Exchange(KCard, KPresent))
		return 72;
	return aChannel.Exchange(KRead, updated);
#endif
	if (aChannel.Send(reset))
		return 40;
#else
	TInt sent = aChannel.Send(write);
#endif
#else
	_LIT8(KSearch, "\x00\x00\x6c\x09\x16\x00\x00\x07\x12\xdc\x0f\x02\x00\xff\x00\x08\x00\xc8\xff\xff"
		"\x00\xe4\x00\x08\x01\x00\x00\xc8");
	_LIT8(KInterrupted, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x12\xdd\x0f\x01\x00\xfb\x00\x08\xfb\x00\x00\x00");
	TInt sent = aChannel.Send(KSearch);
#endif
#ifndef TEST_LOST_RESPONSE
	if (sent || aChannel.Send(reset) || aChannel.Receive(KInterrupted))
		return 31;
#endif
#ifdef TEST_REFRESH_FAILURE
	refreshed[11] = 0xFB;
#endif
	if (aChannel.Receive(refreshed))
		return 20;
#ifdef TEST_REFRESH_FAILURE
#ifdef TEST_REFRESH_ABSENT
	_LIT8(KState, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x05\x13\x00\x00\x00\x00");
	_LIT8(KUnavailable, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xc1\x00\x06");
	_LIT8(KNoFile, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xbb\x64\x06");
	_LIT8(KNoLine, "\x00\x6c\x00\x09\x06\x00\x07\x00\x2c\x2a\x35\x06");
#else
	_LIT8(KState, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x1e\x13\x00\x00\x00\x00");
	_LIT8(KUnavailable, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0a\xc1\x00\x07");
	_LIT8(KNoFile, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xbb\x64\x07");
	_LIT8(KNoLine, "\x00\x6c\x00\x09\x06\x00\x07\x00\x2c\x2a\x35\x07");
#endif
	if (aChannel.Receive(KState) || aChannel.Exchange(KCard, KUnavailable) || aChannel.Exchange(KRead, KNoFile))
		return 33;
	if (aChannel.Exchange(KLine, KNoLine))
		return 79;
	_LIT8(KStale, "\x00\x00\x6c\x5a\x0a\x00\x00\x07\x06\x11\x06\x00\x00\x00\x00\x00");
	_LIT8(KUnknown, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\x06\xf0\x01\x11\x00\x00\x00\x00");
	if (aChannel.Exchange(KStale, KUnknown) || aChannel.Exchange(reset, KRejected))
		return 34;
#ifdef TEST_REFRESH_ABSENT
	User::After(350000);
	if (aChannel.Exchange(KCard, KUnavailable))
		return 35;
#endif
	return KErrNone;
#else
#ifdef TEST_REFRESH_PIN
	_LIT8(KPrompt, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x01\x02\x00\x00\x00\x00");
	if (aChannel.Receive(KPrompt))
		return 27;
#else
	if (aChannel.Receive(KReady))
		return 28;
#endif
	_LIT8(KResetComplete, "\x00\x00\x6c\x5a\x0a\x00\x00\x07\x06\x11\x06\x00\x00\x00\x00\x00");
	done[8] = 6;
	if (aChannel.Exchange(KResetComplete, done))
		return 25;
#ifdef TEST_REFRESH_PIN
	_LIT8(KProtected, "\x00\x6c\x00\x09\x06\x00\x07\x00\x0c\xbb\x64\x02");
	if (aChannel.Exchange(KPinStatus, KLocked) || aChannel.Exchange(KRead, KProtected))
		return 21;
	RIscTest security;
	if (security.Open(8))
		return 29;
	_LIT8(KVerified, "\x00\x6c\x00\x08\x06\x00\x08\x00\x0c\x08\x00\x00");
	TInt r = security.Exchange(verify, KVerified);
	security.Close();
	_LIT8(KSecurityReady, "\x00\x6c\x00\x08\x0a\x00\x07\x00\x00\x10\x05\x13\x00\x00\x00\x00");
	if (r || aChannel.Receive(KSecurityReady) || aChannel.Receive(KReady))
		return 22;
#endif
	TBuf8<104> newMenu(KMenu);
	newMenu[8] = 7;
	if (aChannel.ReceiveFrame(menu) || menu != newMenu)
		return 23;
	response.Copy(KResponse);
	response[8] = response[10] = done[8] = 7;
	if (aChannel.Exchange(response, done) || aChannel.Exchange(reset, KRejected))
		return 24;
	_LIT8(KDuplicate, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\x06\xf0\x01\x11\x00\x00\x00\x00");
	if (aChannel.Exchange(KResetComplete, KDuplicate) || aChannel.Exchange(KCard, KPresent))
		return 30;
#ifdef TEST_REFRESH_WRITE
	_LIT8(KSearch, "\x00\x00\x6c\x09\x22\x00\x00\x07\x01\xdc\x0f\x02\x00\xff\x00\x08\x00\xc8\xff\xff"
		"\x00\xe4\x00\x10\x04\x00\x00\xc8\x00\xdd\x00\xf7\x00\xca\x00\x00\x00\x00\x00\x00");
#if defined(TEST_LOST_RESPONSE) && !defined(TEST_LOST_EXTENSION)
	_LIT8(KHeader, "\x00\x6c\x00\x09\x4a\x00\x07\x00\x01\xdd\x0f\x02");
	_LIT8(KStatus, "\x00\xfb\x00\x08\x01\x00\x00\x00");
	TBuf8<80> committed(KHeader);
	committed.Append(write.Mid(12));
	committed.Append(KStatus);
	TBuf8<80> actual;
	if (aChannel.Send(KSearch) || aChannel.ReceiveFrame(actual) || actual != committed)
		return 41;
#else
	_LIT8(KAlice, "\x00\x6c\x00\x09\x32\x00\x07\x00\x01\xdd\x0f\x02"
		"\x00\xc8\x00\x24\x00\x02\x06\x07\x00\x41\x00\x6c\x00\x69\x00\x63\x00\x65\x00\x00"
		"\x00\x2b\x00\x31\x00\x32\x00\x33\x00\x34\x00\x35\x00\x00\x00\x00\x00\xfb\x00\x08\x01\x00\x00\x00");
	if (aChannel.Exchange(KSearch, KAlice))
		return 36;
#ifndef TEST_LOST_EXTENSION
	write[8] = 0x13;
	write[17] = 1;
	_LIT8(KWritten, "\x00\x6c\x00\x09\x16\x00\x07\x00\x13\xdd\x10\x02"
		"\x00\xfe\x00\x08\x00\xc8\x00\x01\x00\xfb\x00\x08\x01\x00\x00\x00");
	if (aChannel.Exchange(write, KWritten))
		return 37;
#endif
#endif
#else
	TBuf8<28> search(KSearch);
	search[8] = 0x13;
	search[18] = 0;
	search[19] = 248;
	_LIT8(KEnd, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x13\xdd\x0f\x01\x00\xfb\x00\x08\x16\x00\x00\x00");
	if (aChannel.Exchange(search, KEnd))
		return 32;
#endif
	return aChannel.Exchange(KRead, updated);
#endif
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckRefresh(channel);
	channel.Close();
	RDebug::Print(_L("ISI REFRESH regression result %d"), r);
	return r;
}
