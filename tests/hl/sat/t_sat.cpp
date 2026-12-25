#include "isichannel.h"
#include "tap.h"

const TInt KFirstChannel = 21;
const TInt KSecondChannel = 22;
const TInt KAnswerTimeoutUs = 10000000;
const TInt KSilenceUs = 500000;

const TUint8 KResourceSms = 0x02;
const TUint8 KResourceSat = 0x5A;
const TUint8 KCommonMessage = 0xF0;
const TUint8 KSwSuccess = 0x90;
const TUint8 KSmsReserved = 4;
const TUint8 KInfoItem = 1;
const TUint8 KMissingItem = 9;

enum TMessage {
	ESmsRoutingReq = 0x06,
	ESmsConfigureMoControlReq = 0x25,
	ESatCommand = 0x10,
	ESatTerminalResponse = 0x11,
	ESatEnvelope = 0x12,
	ESatResponse = 0x13
};

enum TCommandType {
	EDisplayText = 0x21,
	ESetUpMenu = 0x25
};

// The command follows four bytes of the service. Its tag and length take two bytes if it is short and three otherwise.
const TInt KCommandOffset = EIsiData + 4;
const TInt KDetailsSize = 5;

typedef TBuf8<300> TFrame;

_LIT8(KTakeToolkit, "\x01\x01\x0d\x08\x07\x00\x00\x00\x00\x00");
_LIT8(KMoControlDisabled, "\x01\x55");
_LIT8(KDeviceMe, "\x82\x02\x82\x81");
_LIT8(KDone, "\x83\x01\x00");
_LIT8(KMenuTitle, "Virtual SIM");

static TInt FirstByte(RIsiChannel& aChannel, TUint8 aResource, TUint8 aMessage, const TDesC8& aData) {
	TFrame reply;
	TInt r = aChannel.Ask(aResource, 1, aMessage, aData, reply);
	return r == KErrNone ? reply[EIsiData] : r;
}

static TPtrC8 Details(const TDesC8& aFrame) {
	TInt offset = KCommandOffset + 2;
	if (aFrame.Length() > KCommandOffset + 1 && aFrame[KCommandOffset + 1] == 0x81)
		++offset;
	return aFrame.Length() >= offset + KDetailsSize ? aFrame.Mid(offset, KDetailsSize) : TPtrC8();
}

static TBool IsCommand(const TDesC8& aFrame, TCommandType aType) {
	TPtrC8 details = Details(aFrame);
	return details.Length() == KDetailsSize && aFrame[EIsiResource] == KResourceSat &&
		aFrame[EIsiMessage] == ESatCommand && details[3] == aType;
}

static TInt Respond(RIsiChannel& aChannel, const TDesC8& aCommand, TUint8 aTransaction) {
	TBuf8<16> data;
	data.FillZ(4);
	data[0] = aTransaction;
	data.Append(Details(aCommand));
	data.Append(KDeviceMe);
	data.Append(KDone);
	data[3] = data.Length() - 4;
	TFrame reply;
	TInt r = aChannel.Ask(KResourceSat, aTransaction, ESatTerminalResponse, data, reply);
	if (r != KErrNone)
		return r;
	return reply[EIsiMessage] == ESatResponse ? reply[EIsiData + 2] : reply[EIsiMessage];
}

static TInt Select(RIsiChannel& aChannel, TUint8 aItem) {
	_LIT8(KSelection, "\x00\x09\xd3\x07\x82\x02\x01\x81\x90\x01");
	TBuf8<16> data(KSelection);
	data.Append(aItem);
	TFrame reply;
	TInt r = aChannel.Ask(KResourceSat, 1, ESatEnvelope, data, reply);
	if (r != KErrNone)
		return r;
	return reply[EIsiMessage] == ESatResponse ? reply[EIsiData + 2] : reply[EIsiMessage];
}

static void TestMenu(RIsiChannel& aChannel, RIsiChannel& aOther) {
	Tap::Equal(FirstByte(aChannel, KResourceSms, ESmsConfigureMoControlReq, KMoControlDisabled), KErrNone,
		"start the toolkit");
	TFrame menu;
	Tap::Equal(aChannel.ReceiveWithin(menu, KAnswerTimeoutUs), KErrNone, "the card sends a command");
	TBool isMenu = IsCommand(menu, ESetUpMenu);
	Tap::Check(isMenu, "the command is a menu");
	if (!isMenu)
		return;
	Tap::Check(menu.Find(KMenuTitle) != KErrNotFound, "the menu is the one of the card");

	TUint8 transaction = menu[EIsiTransaction];
	Tap::Equal(Respond(aOther, menu, transaction), KCommonMessage, "another channel cannot answer the card");
	Tap::Equal(Respond(aChannel, menu, transaction + 1), KCommonMessage, "an answer to another command is refused");
	Tap::Equal(Respond(aChannel, menu, transaction), KSwSuccess, "accept the menu");
	Tap::Equal(Respond(aChannel, menu, transaction), KCommonMessage, "a second answer is refused");
}

static void TestSelection(RIsiChannel& aChannel, RIsiChannel& aOther) {
	Tap::Equal(Select(aOther, KInfoItem), KCommonMessage, "another channel cannot select an item");
	Tap::Equal(Select(aChannel, KMissingItem), KCommonMessage, "an item that is not in the menu is refused");
	Tap::Equal(Select(aChannel, KInfoItem), KSwSuccess, "select an item");
	TFrame text;
	Tap::Equal(aChannel.ReceiveWithin(text, KAnswerTimeoutUs), KErrNone, "the card answers the selection");
	TBool isText = IsCommand(text, EDisplayText);
	Tap::Check(isText, "the answer is a text to show");
	if (isText)
		Tap::Equal(Respond(aChannel, text, text[EIsiTransaction]), KSwSuccess, "confirm the text");
	Tap::Equal(aChannel.ReceiveWithin(text, KSilenceUs), KErrTimedOut, "the card has no more commands");
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	RIsiChannel other;
	TInt r = channel.Open(KFirstChannel);
	if (r == KErrNone)
		r = other.Open(KSecondChannel);
	Tap::Equal(r, KErrNone, "open the channels");
	if (r != KErrNone)
		return Tap::Finish();
	Tap::Equal(FirstByte(channel, KResourceSms, ESmsRoutingReq, KTakeToolkit), KErrNone, "take the toolkit");
	Tap::Equal(FirstByte(other, KResourceSms, ESmsRoutingReq, KTakeToolkit), KSmsReserved, "the toolkit has one owner");
	TestMenu(channel, other);
	TestSelection(channel, other);
	channel.Close();
	Tap::Equal(FirstByte(other, KResourceSms, ESmsRoutingReq, KTakeToolkit), KErrNone,
		"closing the channel of the owner frees the toolkit");
	other.Close();
	return Tap::Finish();
}
