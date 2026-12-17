#include <e32debug.h>
#include "isc.h"
#include "../smscb.h"

static TInt CheckParameters(RIscTest& aChannel) {
	_LIT8(KInfo, "\x00\x00\x6c\x02\x06\x00\x00\x07\x06\x16\x00\x00");
	_LIT8(KCount, "\x00\x6c\x00\x02\x06\x00\x07\x00\x06\x17\x00\x03");
	if (aChannel.Exchange(KInfo, KCount))
		return 1;
	_LIT8(KRead, "\x00\x00\x6c\x02\x06\x00\x00\x07\x06\x14\x01\x00");
	_LIT8(KDefault, "\x00\x6c\x00\x02\x16\x00\x07\x00\x06\x15\x00\x01"
		"\x0b\x10\x01\xfd\xff\xff\xff\x01\x82\x08\x02\x04\x03\x91\x21\x43");
	if (aChannel.Exchange(KRead, KDefault))
		return 2;
	_LIT8(KOutside, "\x00\x6c\x00\x02\x06\x00\x07\x00\x06\x15\x08\x00");
	TBuf8<12> request(KRead);
	request[10] = 2;
	_LIT8(KSecond, "\x00\x6c\x00\x02\x16\x00\x07\x00\x06\x15\x00\x01"
		"\x0b\x10\x02\xfd\xff\xff\xff\x01\x82\x08\x02\x04\x03\x91\x65\x87");
	if (aChannel.Exchange(request, KSecond))
		return 32;
	request[10] = 3;
	_LIT8(KEmpty, "\x00\x6c\x00\x02\x0e\x00\x07\x00\x06\x15\x00\x01\x0b\x08\x03\xff\xff\xff\xff\x00");
	if (aChannel.Exchange(request, KEmpty))
		return 33;
	request[10] = 4;
	if (aChannel.Exchange(request, KOutside))
		return 3;
	_LIT8(KWrite, "\x00\x00\x6c\x02\x2e\x00\x00\x07\x07\x12\x00\x01"
		"\x0b\x28\x02\xe0\x00\x04\xaa\x03"
		"\x81\x0c\x06\x00\x04\x2f\x00\x41\x00\x00\x00\x00"
		"\x82\x08\x01\x04\x03\x81\x21\xf3"
		"\x82\x0c\x02\x05\x04\x91\x89\x67\xf5\x00\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\x02\x06\x00\x07\x00\x07\x13\x02\x00");
	TBuf8<52> invalid(KWrite);
	invalid[43] = 12;
	if (aChannel.Exchange(invalid, KRejected))
		return 4;
	invalid.Copy(KWrite);
	invalid[42] = 1;
	if (aChannel.Exchange(invalid, KRejected))
		return 5;
	invalid.Copy(KWrite);
	invalid[15] = 0xE2;
	if (aChannel.Exchange(invalid, KRejected))
		return 8;
	invalid.Copy(KWrite);
	invalid[44] = 11;
	if (aChannel.Exchange(invalid, KRejected))
		return 9;
	request[10] = 2;
	if (aChannel.Exchange(request, KSecond))
		return 6;
	_LIT8(KWritten, "\x00\x6c\x00\x02\x06\x00\x07\x00\x07\x13\x00\x00");
	if (aChannel.Exchange(KWrite, KWritten))
		return 7;
	_LIT8(KUpdated, "\x00\x6c\x00\x02\x2a\x00\x07\x00\x06\x15\x00\x01"
		"\x0b\x24\x02\xe0\x00\x04\xaa\x03"
		"\x81\x08\x04\x00\x04\x2f\x00\x41"
		"\x82\x08\x01\x04\x03\x81\x21\xf3"
		"\x82\x0c\x02\x05\x04\x91\x89\x67\xf5\x00\x00\x00");
	return aChannel.Exchange(request, KUpdated);
}

static TInt CheckBroadcast(RIscTest& aChannel, RIscTest& aOther) {
	_LIT8(KSubjects, "\x10\xff\x20\x01\xff\x02");
	TSmsBroadcastSubjects subjects;
	subjects.Decode(KSubjects().Ptr(), 3);
	if (subjects.iCount != 2 || subjects.iIds[0] != 0x1001 || subjects.iIds[1] != 0x2002)
		return 16;

	_LIT8(KSet, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x03\x0e\x01\x0c\x00\x02\x00\x00\x10\x10\x01\x02");
	_LIT8(KOk, "\x00\x6c\x00\x02\x06\x00\x07\x00\x03\x0f\x00\x00");
	_LIT8(KInvalid, "\x00\x6c\x00\x02\x06\x00\x07\x00\x03\x0f\x02\x00");
	_LIT8(KBusy, "\x00\x6c\x00\x02\x06\x00\x08\x00\x03\x0f\x07\x00");
	_LIT8(KOtherOk, "\x00\x6c\x00\x02\x06\x00\x08\x00\x03\x0f\x00\x00");
	if (aChannel.Exchange(KSet, KOk))
		return 17;
	TBuf8<98> request(KSet);
	request[13] = 3;
	if (aChannel.Exchange(request, KInvalid))
		return 18;
	request[4] = 92;
	request[13] = 41;
	request.AppendFill(0xFF, 78);
	if (aChannel.Exchange(request, KInvalid))
		return 19;
	request.SetLength(96);
	request[4] = 90;
	request[13] = 40;
	if (aChannel.Exchange(request, KOk))
		return 20;
	request.Copy(KSet);
	request[10] = 0;
	if (aOther.Exchange(request, KBusy) || aChannel.Exchange(request, KOk))
		return 21;
	if (aOther.Exchange(KSet, KOtherOk))
		return 22;
	aOther.Close();
	if (aChannel.Exchange(KSet, KOk))
		return 23;
	return aOther.Open(8);
}

static TInt CheckRouting(RIscTest& aChannel, RIscTest& aOther) {
	_LIT8(KRegister, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x02\x06\x01\x01\x0d\x08\x06\x06\x00\x00\x00\x00");
	_LIT8(KAccepted, "\x00\x6c\x00\x02\x06\x00\x07\x00\x02\x07\x00\x00");
	_LIT8(KChannelReserved, "\x00\x6c\x00\x02\x06\x00\x07\x00\x02\x07\x04\x00");
	_LIT8(KReserved, "\x00\x6c\x00\x02\x06\x00\x08\x00\x02\x07\x04\x00");
	_LIT8(KOtherAccepted, "\x00\x6c\x00\x02\x06\x00\x08\x00\x02\x07\x00\x00");
	_LIT8(KToolkit, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x02\x06\x01\x01\x0d\x08\x07\x00\x00\x00\x00\x00");
	_LIT8(KInvalid, "\x00\x6c\x00\x02\x06\x00\x07\x00\x02\x07\x02\x00");
	TBuf8<20> toolkit(KToolkit);
	toolkit[15] = 6;
	if (aChannel.Exchange(toolkit, KInvalid))
		return 24;
	if (aOther.Exchange(KToolkit, KOtherAccepted) || aChannel.Exchange(KToolkit, KChannelReserved))
		return 25;
	TBuf8<20> release(KRegister);
	release[10] = 0;
	if (aChannel.Exchange(KRegister, KAccepted) || aOther.Exchange(release, KReserved))
		return 10;
	_LIT8(KResume, "\x00\x00\x6c\x02\x06\x00\x00\x07\x05\x1e\x00\x00");
	_LIT8(KResumed, "\x00\x6c\x00\x02\x06\x00\x07\x00\x05\x1f\x00\x00");
	_LIT8(KBusy, "\x00\x6c\x00\x02\x06\x00\x08\x00\x05\x1f\x04\x00");
	_LIT8(KInactive, "\x00\x6c\x00\x02\x06\x00\x07\x00\x05\x1f\x05\x00");
	if (aChannel.Exchange(KResume, KResumed) || aOther.Exchange(KResume, KBusy))
		return 34;
	if (aOther.Exchange(KRegister, KReserved) || aChannel.Exchange(release, KAccepted))
		return 11;
	if (aChannel.Exchange(KResume, KInactive))
		return 35;
	if (aOther.Exchange(KRegister, KOtherAccepted))
		return 12;
	aOther.Close();
	if (aChannel.Exchange(KRegister, KAccepted) || aChannel.Exchange(KToolkit, KAccepted))
		return 26;
	_LIT8(KService, "\x00\x00\x6c\x09\x06\x00\x00\x07\x06\x13\x24\x00");
	_LIT8(KAvailable, "\x00\x6c\x00\x09\x06\x00\x07\x00\x06\x14\x24\x01");
	if (aChannel.Exchange(KService, KAvailable))
		return 29;
	_LIT8(KEnable, "\x00\x00\x6c\x02\x06\x00\x00\x07\xc6\x25\x00\x55");
	_LIT8(KEnabled, "\x00\x6c\x00\x02\x06\x00\x07\x00\xc6\x26\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\x02\x06\x00\x07\x00\xc6\x26\x02\x00");
	_LIT8(KNoRoute, "\x00\x6c\x00\x02\x06\x00\x07\x00\xc6\x26\x06\x00");
	TBuf8<12> control(KEnable);
	control[10] = 1;
	if (aChannel.Exchange(control, KRejected) || aChannel.Exchange(KEnable, KEnabled))
		return 30;
	_LIT8(KMenu, "\x00\x6c\x00\x5a\x2a\x00\x07\x00\x01\x10\x00\x00\x00\x21"
		"\xd0\x1d\x81\x03\x01\x25\x00\x82\x02\x81\x82\x85\x0b" "Virtual SIM" "\x8f\x05\x01" "Info" "\x90\x00\x00");
	_LIT8(KResponse, "\x00\x00\x6c\x5a\x16\x00\x00\x07\x01\x11\x01\x00\x00\x0c"
		"\x81\x03\x01\x25\x00\x02\x02\x82\x81\x03\x01\x00\x00\x00");
	_LIT8(KUnknown, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\x01\xf0\x01\x11\x00\x00\x00\x00");
	if (aChannel.Receive(KMenu))
		return 36;
	_LIT8(KDone, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\x01\x13\x00\x00\x90\x00\x00\x00");
	_LIT8(KOtherUnknown, "\x00\x6c\x00\x5a\x0a\x00\x08\x00\x01\xf0\x01\x11\x00\x00\x00\x00");
	if (aOther.Open(8) || aOther.Exchange(KResponse, KOtherUnknown))
		return 38;
	TBuf8<28> wrong(KResponse);
	wrong[17] = 0x21;
	if (aChannel.Exchange(wrong, KUnknown) || aChannel.Exchange(KResponse, KDone) || aChannel.Exchange(KResponse, KUnknown))
		return 37;
	_LIT8(KSelection, "\x00\x00\x6c\x5a\x12\x00\x00\x07\xc7\x12\x00\x09\xd3\x07\x82\x02\x01\x81\x90\x01\x01\x00\x00\x00");
	_LIT8(KSelected, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\xc7\x13\x00\x00\x90\x00\x00\x00");
	_LIT8(KDisplay, "\x07\x00\x02\x10\x00\x00");
	_LIT8(KDetails, "\x81\x03\x02\x21\x80\x82\x02\x81\x02\x8d");
	_LIT8(KBadSelection, "\x00\x6c\x00\x5a\x0a\x00\x07\x00\xc7\xf0\x01\x12\x00\x00\x00\x00");
	TBuf8<24> invalid(KSelection);
	invalid[20] = 2;
	if (aChannel.Exchange(invalid, KBadSelection) || aChannel.Exchange(KSelection().Left(20), KBadSelection))
		return 43;
	TBuf8<280> display;
	if (aChannel.Exchange(KSelection, KSelected) || aChannel.ReceiveFrame(display))
		return 39;
	if (display.Length() < 30 || display[3] != 0x5A || display.Mid(6, 6) != KDisplay || display[14] != 0xD0)
		return 40;
	TInt start = display[15] == 0x81 ? 17 : 16;
	TInt end = 12 + (display[12] << 8) + display[13];
	if (end < start + 13 || end + 2 > display.Length() || display.Mid(start, 10) != KDetails ||
		display[end] != 0x90 || display[end + 1])
		return 41;
	TBuf8<28> displayed(KResponse);
	displayed[8] = displayed[10] = displayed[16] = 2;
	displayed[17] = 0x21;
	displayed[18] = 0x80;
	TBuf8<16> done(KDone);
	done[8] = 2;
	if (aChannel.Exchange(displayed, done))
		return 42;
	toolkit.Copy(KToolkit);
	toolkit[10] = 0;
	if (aChannel.Exchange(toolkit, KAccepted))
		return 27;
	if (aChannel.Exchange(KEnable, KNoRoute))
		return 31;
	if (aOther.Exchange(KRegister, KReserved))
		return 28;
	return aOther.Exchange(KToolkit, KOtherAccepted);
}

static TInt CheckBearer(RIscTest& aChannel) {
	_LIT8(KCircuit, "\x00\x00\x6c\x02\x0e\x00\x00\x07\x00\x18\x00\x01\x10\x08\x01\xfb\x00\x00\x00\x00");
	_LIT8(KAccepted, "\x00\x6c\x00\x02\x06\x00\x07\x00\x00\x19\x00\x00");
	_LIT8(KInvalid, "\x00\x6c\x00\x02\x06\x00\x07\x00\x00\x19\x00\x02");
	if (aChannel.Exchange(KCircuit, KAccepted))
		return 13;
	TBuf8<20> request(KCircuit);
	request[18] = 1;
	if (aChannel.Exchange(request, KAccepted))
		return 14;
	request[18] = 2;
	if (aChannel.Exchange(request, KInvalid))
		return 15;
	return aChannel.Exchange(KCircuit().Left(18), KInvalid);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = channel.Open(7);
	if (r == KErrNone)
		r = CheckParameters(channel);
	if (r == KErrNone)
		r = CheckBearer(channel);
	RIscTest other;
	if (r == KErrNone)
		r = other.Open(8);
	if (r == KErrNone)
		r = CheckBroadcast(channel, other);
	if (r == KErrNone)
		r = CheckRouting(channel, other);
	other.Close();
	channel.Close();
	RDebug::Print(_L("ISI SMSP regression result %d"), r);
	return r;
}
