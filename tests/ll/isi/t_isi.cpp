#include "isichannel.h"
#include "tap.h"

const TInt KFirstChannel = 20;
const TInt KSecondChannel = 40;
const TInt KSilenceUs = 200000;
const TInt KStackSize = 0x2000;

const TUint8 KNameService = 0xDB;
const TUint8 KNameQuery = 0x01;
const TUint8 KNameQueryReply = 0x02;
const TUint8 KNameAdd = 0x05;
const TUint8 KCall = 0x01;
const TUint8 KCallCreate = 0x01;
const TUint8 KCallPropertySet = 0x21;
const TUint8 KSms = 0x02;
const TUint8 KSmsSetBearer = 0x18;
const TUint8 KUnknownResource = 0x7E;
const TUint8 KOwnResource = 0x7D;

typedef TBuf8<128> TFrame;

_LIT8(KNameEntry, "\x00\x00\x12\x34\x56\x78\x6c\x14\x00\x00");
_LIT8(KNameLookup, "\x00\x00\x12\x34\x56\x78\xff\xff\xff\xff");
_LIT8(KNameAdded, "\x06\x00\x00");
_LIT8(KNameFound, "\x00\x01\x00\x01\x00\x00\x12\x34\x56\x78\x6c\x14\x00\x00");

static TInt AskName(RIsiChannel& aChannel, TUint8 aTransaction, TDes8& aReply) {
	return aChannel.Ask(KNameService, aTransaction, KNameQuery, KNameLookup, aReply);
}

static void CheckNameReply(const TDesC8& aReply, TUint8 aTransaction, const char* aName) {
	TFrame expected;
	expected.Append(KFirstChannel);
	expected.Append(0);
	expected.Append(aTransaction);
	expected.Append(KNameQueryReply);
	expected.Append(KNameFound);
	Tap::Equal(RIsiChannel::Tail(aReply, EIsiReceiverObject), expected, aName);
}

static void CheckUnknownResource(const TDesC8& aReply, TUint8 aMessage, const char* aName) {
	TBuf8<7> expected(_L8("\xf0\x01"));
	expected.Append(aMessage);
	expected.AppendFill(0, 4);
	Tap::Equal(RIsiChannel::Tail(aReply, EIsiMessage), expected, aName);
}

static void TestRequests(RIsiChannel& aChannel) {
	TFrame reply;
	Tap::Equal(aChannel.Ask(KNameService, 1, KNameAdd, KNameEntry, reply), KErrNone, "add a name");
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KNameAdded, "the name is added");
	Tap::Equal(AskName(aChannel, 2, reply), KErrNone, "look the name up");
	CheckNameReply(reply, 2, "the answer has the address, the transaction and the entry");
	Tap::Equal(aChannel.Ask(KUnknownResource, 3, 0x11, KNullDesC8, reply), KErrNone, "ask an unknown resource");
	CheckUnknownResource(reply, 0x11, "an unknown resource says that it does not exist");
}

// The requests of the TSY of RM-170 for a call to 5551234.
static void TestCallRefusal(RIsiChannel& aChannel) {
	_LIT8(KProperty, "\xa1\x02\x13\x04\xa1\x00\xa0\x08\x00\x00\xff\xff\x00\x00");
	_LIT8(KPropertySet, "\x22\xa1\x01\x13\x04\xa1\x00");
	_LIT8(KNumber, "\x00\x02\x07\x04\xa5\x00\x03\x14\x01\x00\x00\x07"
		"\x00\x35\x00\x35\x00\x35\x00\x31\x00\x32\x00\x33\x00\x34");
	_LIT8(KNoCoverage, "\x02\x00\x01\x08\x04\x02\x0f");
	TFrame reply;
	aChannel.Ask(KCall, 10, KCallPropertySet, KProperty, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KPropertySet, "a property of the calls is set");
	aChannel.Ask(KCall, 11, KCallCreate, KNumber, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KNoCoverage, "a call is refused without a network");
}

// The TSY of RM-170 waits a minute for the answer to its preference and fails the request of the client without it.
static void TestSmsBearer(RIsiChannel& aChannel) {
	_LIT8(KPacketPreferred, "\x00\x01\x10\x08\x01\xfb\x00\x00\x01\x00");
	_LIT8(KUnknownBearer, "\x00\x01\x10\x08\x01\xfb\x00\x00\x02\x00");
	_LIT8(KAccepted, "\x19\x00\x00");
	_LIT8(KInvalidParameter, "\x19\x00\x02");
	TFrame reply;
	aChannel.Ask(KSms, 12, KSmsSetBearer, KPacketPreferred, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KAccepted, "the bearer of messages is accepted");
	aChannel.Ask(KSms, 13, KSmsSetBearer, KUnknownBearer, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KInvalidParameter, "an unknown bearer is refused");
}

static void TestOwnership() {
	RIsiChannel other;
	Tap::Equal(other.Open(KFirstChannel), KErrAlreadyExists, "a channel has one owner");
}

static void CheckKeptMessage(RIsiChannel& aChannel, TInt aResult, TUint8 aTransaction) {
	TFrame reply;
	Tap::Equal(aResult, KErrNoMemory, "a short buffer is refused");
	Tap::Equal(aChannel.NeededLength(), EIsiData + KNameFound().Length(), "the driver tells the needed length");
	Tap::Equal(aChannel.ReceiveWithin(reply, KSilenceUs), KErrNone, "receive again with enough space");
	CheckNameReply(reply, aTransaction, "the message was kept");
}

// The message meets the short buffer in the queue of the channel or in a receive that already waits.
static void TestShortBuffer(RIsiChannel& aChannel) {
	TBuf8<EIsiData> small;
	aChannel.Send(KNameService, 4, KNameQuery, KNameLookup);
	User::After(KSilenceUs);
	CheckKeptMessage(aChannel, aChannel.ReceiveWithin(small, KSilenceUs), 4);

	TRequestStatus status;
	aChannel.Receive(status, small);
	aChannel.Send(KNameService, 5, KNameQuery, KNameLookup);
	User::WaitForRequest(status);
	CheckKeptMessage(aChannel, status.Int(), 5);
}

static void TestCancel(RIsiChannel& aChannel) {
	TFrame frame;
	TRequestStatus status;
	TRequestStatus rejected;
	Tap::Equal(aChannel.Receive(status, frame), KErrNone, "start receiving");
	Tap::Equal(aChannel.Receive(rejected, frame), KErrInUse, "a second receive is refused");
	aChannel.CancelReceive();
	User::WaitForRequest(status);
	Tap::Equal(status.Int(), KErrCancel, "cancel the receive");
	Tap::Equal(AskName(aChannel, 6, frame), KErrNone, "the channel works after the cancel");
	CheckNameReply(frame, 6, "the answer after the cancel is complete");
}

static void TestServedResource(RIsiChannel& aClient) {
	_LIT8(KServed, "\x7d");
	_LIT8(KQuestion, "question");
	RIsiChannel server;
	TFrame frame;
	Tap::Equal(server.Open(KSecondChannel, KServed), KErrNone, "open a channel that serves a resource");
	Tap::Equal(aClient.Send(KOwnResource, 7, 0x22, KQuestion), KErrNone, "send a request to it");
	Tap::Equal(server.ReceiveWithin(frame, KSilenceUs), KErrNone, "the serving channel gets the request");
	TFrame expected;
	expected.Append(KSecondChannel);
	expected.Append(KFirstChannel);
	expected.Append(7);
	expected.Append(0x22);
	expected.Append(KQuestion);
	Tap::Equal(RIsiChannel::Tail(frame, EIsiReceiverObject), expected, "the request has its addresses and data");
	server.Close();
	Tap::Equal(aClient.Ask(KOwnResource, 8, 0x22, KNullDesC8, frame), KErrNone, "ask after the server is gone");
	CheckUnknownResource(frame, 0x22, "the resource left with its channel");
}

static void TestClose(RIsiChannel& aChannel) {
	TFrame frame;
	TRequestStatus status;
	aChannel.Receive(status, frame);
	aChannel.Close();
	User::WaitForRequest(status);
	Tap::Equal(status.Int(), KErrCancel, "closing the channel ends its receive");
	Tap::Equal(aChannel.Open(KFirstChannel), KErrNone, "open the channel again");

	aChannel.Send(KNameService, 9, KNameQuery, KNameLookup);
	aChannel.Close();
	Tap::Equal(aChannel.Open(KFirstChannel), KErrNone, "open the channel after an unread answer");
	Tap::Equal(aChannel.ReceiveWithin(frame, KSilenceUs), KErrTimedOut, "the new session gets no old answer");
}

static TInt HoldChannel(TAny*) {
	RIsiChannel channel;
	TFrame frame;
	TRequestStatus status;
	TInt r = channel.Open(KSecondChannel);
	if (r == KErrNone)
		r = channel.Receive(status, frame);
	RThread::Rendezvous(r);
	User::WaitForAnyRequest();
	return KErrNone;
}

static void TestClientDeath() {
	RThread client;
	Tap::Equal(client.Create(_L("IsiClient"), HoldChannel, KStackSize, NULL, NULL), KErrNone, "create a client");
	TRequestStatus started;
	TRequestStatus died;
	client.Rendezvous(started);
	client.Logon(died);
	client.Resume();
	User::WaitForRequest(started);
	Tap::Equal(started.Int(), KErrNone, "the client waits for a message");
	client.Kill(KErrNone);
	User::WaitForRequest(died);
	client.Close();
	RIsiChannel channel;
	Tap::Equal(channel.Open(KSecondChannel), KErrNone, "the channel of a dead client is free");
	channel.Close();
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KFirstChannel);
	Tap::Equal(r, KErrNone, "open a channel");
	if (r != KErrNone)
		return Tap::Finish();
	TestRequests(channel);
	TestCallRefusal(channel);
	TestSmsBearer(channel);
	TestOwnership();
	TestShortBuffer(channel);
	TestCancel(channel);
	TestServedResource(channel);
	TestClose(channel);
	TestClientDeath();
	channel.Close();
	return Tap::Finish();
}
