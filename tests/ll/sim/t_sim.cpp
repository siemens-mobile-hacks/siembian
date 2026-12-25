#include "d_sim.h"
#include "hostlink.h"
#include "tap.h"

enum TPinCommand {
	EVerify = 0x20,
	EChange = 0x24,
	EUnblock = 0x2C
};

// The card of the host runner: PIN 1234, PUK 12345678, IMSI 001010123456789.
_LIT8(KPin, "1234");
_LIT8(KNewPin, "4321");
_LIT8(KWrongPin, "9999");
_LIT8(KPuk, "12345678");
_LIT8(KImsi, "\x08\x09\x10\x10\x10\x32\x54\x76\x98");
const TInt KReopenCount = 5;
const TInt KPinTries = 3;

struct TBadAtr {
	const char* iInsert;
	TInt iResult;
	const char* iName;
};

static const TBadAtr KBadAtrs[] = {
	{ "SIM_ATR none", KErrNotFound, "a silent card is absent" },
	{ "SIM_ATR 3F", KErrNotSupported, "the inverse convention is not supported" },
	{ "SIM_ATR 00", KErrCorrupt, "an invalid first character is rejected" },
	{ "SIM_ATR 3B", KErrTimedOut, "an answer that stops after the first character times out" },
	{ "SIM_ATR 3B1500", KErrTimedOut, "an answer that stops in the middle times out" }
};

static void TestBadAtr(RSimTest& aSim) {
	for (TUint i = 0; i < sizeof(KBadAtrs) / sizeof(KBadAtrs[0]); ++i) {
		HostLink::Run(KBadAtrs[i].iInsert);
		Tap::Equal(aSim.OpenCard(), KBadAtrs[i].iResult, KBadAtrs[i].iName);
	}
	HostLink::Run("SIM_ATR default");
	Tap::Equal(aSim.OpenCard(), KErrNone, "a good card opens after the failures");
}

// A leaked interrupt, DMA channel or clock makes one of the next openings fail.
static void TestReopen(RSimTest& aSim) {
	TInt opened = 0;
	while (opened < KReopenCount && aSim.OpenCard() == KErrNone)
		++opened;
	Tap::Equal(opened, KReopenCount, "open the card again and again");

	RSimTest second;
	Tap::Equal(second.Open(), KErrNone, "open a second channel");
	Tap::Equal(second.OpenCard(), KErrInUse, "the card has one owner");
	second.Close();
	Tap::Equal(aSim.State().iPinAttempts, KPinTries, "the owner keeps the card");
}

static void TestPin(RSimTest& aSim) {
	TBuf8<KSimTestSmsSize> record;
	TSimTestState state = aSim.State();
	Tap::Check(state.iPinRequired, "the card asks for the PIN");
	Tap::Equal(state.iImsi, KNullDesC8, "no subscriber identity before the PIN");
	Tap::Equal(aSim.ReadSms(1, record), KErrNotSupported, "no messages before the PIN");
	Tap::Equal(aSim.ExecutePin(EVerify, KWrongPin), KErrAccessDenied, "a wrong PIN is refused");
	Tap::Equal(aSim.State().iPinAttempts, KPinTries - 1, "the wrong PIN costs one attempt");
	Tap::Equal(aSim.OpenCard(), KErrNone, "reset the card");
	Tap::Equal(aSim.State().iPinAttempts, KPinTries - 1, "the attempts come from the card");
	Tap::Equal(aSim.ExecutePin(EVerify, KPin), KErrNone, "the right PIN is accepted");
	state = aSim.State();
	Tap::Check(!state.iPinRequired, "the card does not ask for the PIN again");
	Tap::Equal(state.iImsi, KImsi, "the PIN gives access to the subscriber identity");
	Tap::Equal(state.iPinAttempts, KPinTries, "the right PIN restores the attempts");
}

static void TestBlockedPin(RSimTest& aSim) {
	Tap::Equal(aSim.ExecutePin(EChange, KPin, KNewPin), KErrNone, "change the PIN");
	aSim.OpenCard();
	Tap::Equal(aSim.ExecutePin(EVerify, KPin), KErrAccessDenied, "the old PIN is refused");
	aSim.ExecutePin(EVerify, KWrongPin);
	Tap::Equal(aSim.ExecutePin(EVerify, KWrongPin), KErrLocked, "the third wrong PIN blocks the card");
	Tap::Equal(aSim.ExecutePin(EVerify, KNewPin), KErrLocked, "a blocked card refuses the right PIN");
	Tap::Equal(aSim.ExecutePin(EUnblock, KPuk, KPin), KErrNone, "the PUK sets a new PIN");
	Tap::Equal(aSim.State().iImsi, KImsi, "the unblocked card is readable");
}

static void TestMessages(RSimTest& aSim) {
	TBuf8<KSimTestSmsSize> record;
	TBuf8<KSimTestSmsSize> written;
	written.Fill(0xFF, KSimTestSmsSize);
	written[0] = 1;
	for (TInt i = 1; i < 40; ++i)
		written[i] = i;
	Tap::Equal(aSim.ReadSms(1, record), KErrNotFound, "the message slot is empty");
	Tap::Equal(aSim.WriteSms(1, written), KErrNone, "write a message");
	aSim.OpenCard();
	aSim.ExecutePin(EVerify, KPin);
	Tap::Equal(aSim.ReadSms(1, record), KErrNone, "read the message after a reset");
	Tap::Equal(record, written, "the message is unchanged");
	written.Fill(0xFF, KSimTestSmsSize);
	written[0] = 0;
	Tap::Equal(aSim.WriteSms(1, written), KErrNone, "delete the message");
	Tap::Equal(aSim.ReadSms(1, record), KErrNotFound, "the message slot is empty again");
}

GLDEF_C TInt E32Main() {
	if (!HostLink::IsEmulator()) {
		Tap::Skip("SIM card", "blocks the PIN and writes messages, so it only runs in the emulator");
		return Tap::Finish();
	}
	Tap::Equal(User::LoadLogicalDevice(_L("d_sim")), KErrNone, "load the test driver");
	RSimTest sim;
	Tap::Equal(sim.Open(), KErrNone, "open the test driver");
	TestBadAtr(sim);
	TestReopen(sim);
	TestPin(sim);
	TestBlockedPin(sim);
	TestMessages(sim);
	sim.Close();
	return Tap::Finish();
}
