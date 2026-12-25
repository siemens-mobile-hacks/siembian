#include "isichannel.h"
#include "tap.h"

const TInt KChannel = 21;
const TInt KCodeSize = 11;

const TUint8 KResourceSecurity = 0x08;
const TUint8 KResourceSim = 0x09;
const TUint8 KPinSelector = 0x02;

enum TMessage {
	ECodeStateReq = 0x01,
	EChangePinReq = 0x04,
	EReadImsiReq = 0x1D,
	EProviderNameReq = 0x21,
	EVoiceMailReq = 0x2B,
	EForwardingReq = 0x2D,
	EServiceProfileReq = 0x31,
	EOperatorNameReq = 0x33
};

enum TPinAction {
	EDisablePin = 0x00,
	EEnablePin = 0x01,
	EQueryPin = 0x04
};

enum TPinReply {
	EPinOk = 0x02,
	EPinFail = 0x03,
	EPinChanged = 0x05
};

const TUint8 KSimOk = 0x01;
const TUint8 KSimInvalidFile = 0x45;
const TInt KWrittenFlagsOffset = 10;
const TInt KReadFlagsOffset = 14;
const TInt KFlagCount = 4;

typedef TBuf8<128> TFrame;

// One of the two sets of flags that CPHS adds to a card.
struct TFlagFile {
	TUint8 iMessage;
	TUint8 iReadService;
	TUint8 iWriteService;
	TUint8 iBlock;
	const char* iName;
};

// tests/host/src/simStorage.ts and the IMSI of the runner define the contents of the card.
_LIT8(KImsiRequest, "\x2d\x00");
_LIT8(KImsi, "\x2d\x01\x08\x09\x10\x10\x10\x32\x54\x76\x98");
_LIT8(KProviderRequest, "\x2c\x00");
_LIT8(KProvider, "Simba Mobile");
_LIT8(KOperatorRequest, "\x3e\x00");
_LIT8(KOperator, "Simba");
_LIT8(KProfileRequest, "\x3b\x00\x00");
// Bits 3 and 7 of the first service group.
_LIT8(KProfileStart, "\x3b\x01\x00\x00\x00\x00\x01\x00\x00\x00\x01\x00\x00\x00");
_LIT8(KInactive, "\x05\x05\x05\x05");
_LIT8(KFirstActive, "\x0a\x05\x05\x05");
_LIT8(KWrongFlags, "\x03\x05\x05\x05");
_LIT8(KPin, "1234");
_LIT8(KNewPin, "4321");
_LIT8(KWrongPin, "1111");

static TPtrC8 Ask(RIsiChannel& aChannel, TUint8 aMessage, const TDesC8& aData, TFrame& aReply) {
	TInt r = aChannel.Ask(KResourceSim, 1, aMessage, aData, aReply);
	return r == KErrNone ? aReply.Mid(EIsiData) : TPtrC8();
}

static void CheckName(const TDesC8& aAnswer, const TDesC8& aName, const char* aTitle) {
	TBuf8<64> expected;
	expected.Append(KSimOk);
	for (TInt i = 0; i <= aName.Length(); ++i) {
		expected.Append(0);
		expected.Append(i < aName.Length() ? aName[i] : 0);
	}
	TInt start = Min(aAnswer.Length(), 1);
	Tap::Equal(aAnswer.Mid(start, Min(aAnswer.Length() - start, expected.Length())), expected, aTitle);
}

static void TestIdentity(RIsiChannel& aChannel) {
	TFrame reply;
	Tap::Equal(Ask(aChannel, EReadImsiReq, KImsiRequest, reply), KImsi, "read the subscriber identity");
	CheckName(Ask(aChannel, EProviderNameReq, KProviderRequest, reply), KProvider, "read the provider name");
	CheckName(Ask(aChannel, EOperatorNameReq, KOperatorRequest, reply), KOperator, "read the operator name");
	TPtrC8 profile = Ask(aChannel, EServiceProfileReq, KProfileRequest, reply);
	Tap::Equal(profile.Left(Min(profile.Length(), KProfileStart().Length())), KProfileStart, "read the service profile");
}

static TInt WriteFlags(RIsiChannel& aChannel, const TFlagFile& aFile, const TDesC8& aFlags) {
	TBuf8<KWrittenFlagsOffset + KFlagCount> data;
	data.FillZ(KWrittenFlagsOffset);
	data[0] = aFile.iWriteService;
	data[1] = 1;
	data[2] = 0x01;
	data[3] = aFile.iBlock;
	data[5] = 12;
	data.Append(aFlags);
	TFrame reply;
	TPtrC8 answer = Ask(aChannel, aFile.iMessage, data, reply);
	return answer.Length() > 1 ? answer[1] : KErrCorrupt;
}

static void CheckFlags(RIsiChannel& aChannel, const TFlagFile& aFile, const TDesC8& aFlags, const char* aTitle) {
	TBuf8<2> data;
	data.FillZ(2);
	data[0] = aFile.iReadService;
	TFrame reply;
	TPtrC8 answer = Ask(aChannel, aFile.iMessage, data, reply);
	Tap::Equal(answer.Mid(Min(answer.Length(), KReadFlagsOffset)), aFlags, aTitle);
}

static void TestFlags(RIsiChannel& aChannel) {
	const TFlagFile files[] = {
		{ EVoiceMailReq, 0x02, 0x01, 0xA4, "voice mail" },
		{ EForwardingReq, 0x04, 0x03, 0xA6, "call forwarding" }
	};
	for (TUint i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
		const TFlagFile& file = files[i];
		Tap::Print("    # %s\n", file.iName);
		CheckFlags(aChannel, file, KInactive, "no flag is set");
		Tap::Equal(WriteFlags(aChannel, file, KFirstActive), KSimOk, "set the flag of the first line");
		CheckFlags(aChannel, file, KFirstActive, "only the flag of the first line is set");
		Tap::Equal(WriteFlags(aChannel, file, KWrongFlags), KSimInvalidFile, "an unknown value is refused");
		CheckFlags(aChannel, file, KFirstActive, "the refused value changes nothing");
		Tap::Equal(WriteFlags(aChannel, file, KInactive), KSimOk, "clear the flag");
	}
}

static TInt AskPin(RIsiChannel& aChannel, TPinAction aAction, const TDesC8& aPin, TInt aReplyOffset, TFrame& aReply) {
	TBuf8<2 + KCodeSize> data;
	data.Append(KPinSelector);
	data.Append(aAction);
	data.Append(aPin);
	data.AppendFill(0, 2 + KCodeSize - data.Length());
	TInt r = aChannel.Ask(KResourceSecurity, 1, ECodeStateReq, data, aReply);
	if (r != KErrNone)
		return r;
	return aReply.Length() > aReplyOffset ? aReply[aReplyOffset] : KErrCorrupt;
}

static TInt SetPin(RIsiChannel& aChannel, TPinAction aAction, const TDesC8& aPin) {
	TFrame reply;
	return AskPin(aChannel, aAction, aPin, EIsiMessage, reply);
}

static TInt ChangePin(RIsiChannel& aChannel, const TDesC8& aOld, const TDesC8& aNew) {
	TBuf8<1 + 2 * KCodeSize> data;
	data.Append(KPinSelector);
	data.Append(aOld);
	data.AppendFill(0, 1 + KCodeSize - data.Length());
	data.Append(aNew);
	data.AppendFill(0, data.MaxLength() - data.Length());
	TFrame reply;
	TInt r = aChannel.Ask(KResourceSecurity, 1, EChangePinReq, data, reply);
	return r == KErrNone ? reply[EIsiMessage] : r;
}

static TInt IsPinOn(RIsiChannel& aChannel) {
	TFrame reply;
	return AskPin(aChannel, EQueryPin, KNullDesC8, EIsiData, reply);
}

static void TestPin(RIsiChannel& aChannel) {
	Tap::Equal(IsPinOn(aChannel), 0, "the card starts without the PIN check");
	TFrame reply;
	Tap::Equal(AskPin(aChannel, EEnablePin, KWrongPin, EIsiMessage, reply), EPinFail, "a wrong PIN is refused");
	Tap::Equal(reply[EIsiData + 1], 2, "the service reports the attempts that are left");
	Tap::Equal(IsPinOn(aChannel), 0, "the refused PIN changes nothing");
	Tap::Equal(SetPin(aChannel, EEnablePin, KPin), EPinOk, "switch the PIN check on");
	Tap::Equal(IsPinOn(aChannel), 1, "the PIN check is on");
	Tap::Equal(ChangePin(aChannel, KPin, KNewPin), EPinChanged, "change the PIN");
	Tap::Equal(ChangePin(aChannel, KNewPin, KPin), EPinChanged, "the new PIN is valid");
	Tap::Equal(SetPin(aChannel, EDisablePin, KPin), EPinOk, "switch the PIN check off");
	Tap::Equal(IsPinOn(aChannel), 0, "the PIN check is off");
}

class RSimHistory : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(_L("SimHistory"), TVersion(), KNullUnit, NULL, NULL);
	}
};

// The history has the hashes of the cards that the phone has seen.
static void TestHistory() {
	RSimHistory history;
	Tap::Equal(history.Open(), KErrPermissionDenied, "another program cannot open the history of the cards");
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KChannel);
	Tap::Equal(r, KErrNone, "open a channel to the SIM service");
	if (r != KErrNone)
		return Tap::Finish();
	TestIdentity(channel);
	TestFlags(channel);
	TestPin(channel);
	TestHistory();
	channel.Close();
	return Tap::Finish();
}
