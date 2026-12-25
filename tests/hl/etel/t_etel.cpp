#include "etelclient.h"
#include "isichannel.h"
#include "tap.h"

_LIT(KPhoneModule, "phonetsy.tsy");
_LIT8(KSubscriber, "001010123456789");
_LIT(KSimStore, "S14");
_LIT8(KServiceCentre, "+1234567890");
const TInt KInternationalNumber = 1;
const TInt KIsdnNumberPlan = 1;
const TInt KSimMessages = 20;
const TInt KMessageIndex = 3;
const TInt KTestChannel = 20;
const TUint8 KSimResource = 0x09;
const TUint8 KSimStatusRequest = 0xC0;
const TInt KMessageSlots = 32;
const TInt KRequestTimeoutUs = 20000000;

// "ABCDEFGH" from +5678 on 16 December 2026.
_LIT8(KDeliverPdu, "\x04\x04\x91\x65\x87\x00\x00\x62\x21\x61\x21\x43\x65\x00\x08\x41\xE1\x90\x58\x34\x1E\x91");
// The same text to +5678 with the message reference 5.
_LIT8(KSubmitPdu, "\x01\x05\x04\x91\x65\x87\x00\x00\x08\x41\xE1\x90\x58\x34\x1E\x91");

struct TMessage {
	const TDesC8* iPdu;
	RMobileSmsStore::TMobileSmsStoreStatus iStatus;
	const char* iTitle;
};

static TInt WaitFor(TRequestStatus& aStatus) {
	RTimer timer;
	timer.CreateLocal();
	TRequestStatus expired;
	timer.After(expired, KRequestTimeoutUs);
	User::WaitForRequest(aStatus, expired);
	TInt r = KErrTimedOut;
	if (aStatus != KRequestPending) {
		r = aStatus.Int();
		timer.Cancel();
		User::WaitForRequest(expired);
	}
	timer.Close();
	return r;
}

static void CheckDigits(const TDesC& aActual, const TDesC8& aExpected, const char* aName) {
	TBuf8<100> digits;
	digits.Copy(aActual);
	Tap::Equal(digits, aExpected, aName);
}

static void TestSim(RMobilePhone& aPhone) {
	TRequestStatus status;
	RMobilePhone::TMobilePhoneSubscriberId subscriber;
	aPhone.GetSubscriberId(status, subscriber);
	TInt r = WaitFor(status);
	Tap::Equal(r, KErrNone, "read the subscriber");
	CheckDigits(subscriber, KSubscriber, "the subscriber is the one of the card");
	if (r == KErrTimedOut)
		return;

	RMobilePhone::TMobilePhoneRegistrationStatus registration = RMobilePhone::ERegistrationUnknown;
	aPhone.GetNetworkRegistrationStatus(status, registration);
	r = WaitFor(status);
	Tap::Equal(r, KErrNone, "read the registration");
	Tap::Equal(registration, RMobilePhone::ENotRegisteredNoService, "a phone without radio has no service");
}

static TInt ReadMessage(RMobileSmsStore& aStore, RMobileSmsStore::TMobileGsmSmsEntryV1& aEntry) {
	TRequestStatus status;
	TPckg<RMobileSmsStore::TMobileGsmSmsEntryV1> package(aEntry);
	aStore.Read(status, package);
	return WaitFor(status);
}

static TInt WriteMessage(RMobileSmsStore& aStore, RMobileSmsStore::TMobileGsmSmsEntryV1& aEntry) {
	TRequestStatus status;
	TPckg<RMobileSmsStore::TMobileGsmSmsEntryV1> package(aEntry);
	aStore.Write(status, package);
	return WaitFor(status);
}

// The TSY knows the slots of the card only after the first of these requests.
static void CheckStoreSize(RMobileSmsMessaging& aMessaging, TInt aUsedSlots) {
	TRequestStatus status;
	RMobilePhoneStore::TMobilePhoneStoreInfoV1 info;
	TPckg<RMobilePhoneStore::TMobilePhoneStoreInfoV1> package(info);
	aMessaging.GetMessageStoreInfo(status, 0, package);
	Tap::Equal(WaitFor(status), KErrNone, "read the size of the message store");
	Tap::Equal(info.iTotalEntries, KSimMessages, "the store has every slot of the card");
	Tap::Equal(info.iUsedEntries, aUsedSlots, "the used slots are counted");
}

static void TestMessage(RMobileSmsMessaging& aMessaging, RMobileSmsStore& aStore, const TMessage& aMessage) {
	Tap::Print("    # %s\n", aMessage.iTitle);
	RMobileSmsStore::TMobileGsmSmsEntryV1 message;
	message.iIndex = KMessageIndex;
	message.iMsgStatus = aMessage.iStatus;
	message.iServiceCentre.iTypeOfNumber = KInternationalNumber;
	message.iServiceCentre.iNumberPlan = KIsdnNumberPlan;
	message.iServiceCentre.iTelNumber.Copy(KServiceCentre);
	message.iMsgData = *aMessage.iPdu;
	Tap::Equal(WriteMessage(aStore, message), KErrNone, "store a message");

	RMobileSmsStore::TMobileGsmSmsEntryV1 stored;
	stored.iIndex = KMessageIndex;
	Tap::Equal(ReadMessage(aStore, stored), KErrNone, "read the message");
	Tap::Equal(stored.iMsgData, *aMessage.iPdu, "the message is unchanged");
	CheckDigits(stored.iServiceCentre.iTelNumber, KServiceCentre, "the service centre is unchanged");
	Tap::Equal(stored.iMsgStatus, aMessage.iStatus, "the status is unchanged");
	CheckStoreSize(aMessaging, 1);

	TRequestStatus status;
	aStore.Delete(status, KMessageIndex);
	Tap::Equal(WaitFor(status), KErrNone, "delete the message");
	Tap::Equal(ReadMessage(aStore, stored), KErrNotFound, "the message is gone");
}

static void TestMessages(RMobileSmsMessaging& aMessaging, RMobileSmsStore& aStore) {
	const TMessage messages[] = {
		{ &KDeliverPdu, RMobileSmsStore::EStoredMessageUnread, "a received message" },
		{ &KSubmitPdu, RMobileSmsStore::EStoredMessageSent, "a sent message" }
	};
	CheckStoreSize(aMessaging, 0);
	for (TUint i = 0; i < sizeof(messages) / sizeof(messages[0]); ++i)
		TestMessage(aMessaging, aStore, messages[i]);
}

// The TSY uses the messages of the card after the ready indication. The S60 start asks for it with this query.
static TInt AnnounceReadySim() {
	RIsiChannel channel;
	TInt r = channel.Open(KTestChannel);
	if (r != KErrNone)
		return r;
	_LIT8(KCardStatus, "\x00\x00");
	TBuf8<32> reply;
	r = channel.Ask(KSimResource, 1, KSimStatusRequest, KCardStatus, reply);
	channel.Close();
	return r;
}

static void TestMessageStore(RMobilePhone& aPhone) {
	RMobileSmsMessaging messaging;
	TInt r = messaging.Open(aPhone);
	Tap::Equal(r, KErrNone, "open the messaging");
	if (r != KErrNone)
		return;
	RMobileSmsStore store;
	r = store.Open(messaging, KSimStore);
	Tap::Equal(r, KErrNone, "open the message store");
	if (r == KErrNone) {
		TestMessages(messaging, store);
		store.Close();
	}
	messaging.Close();
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	RTelServer server;
	TInt r = server.Connect(KMessageSlots);
	Tap::Equal(r, KErrNone, "connect to the telephony server");
	if (r != KErrNone)
		return Tap::Finish();
	r = server.LoadPhoneModule(KPhoneModule);
	Tap::Equal(r, KErrNone, "load the phone module");
	TInt phones = 0;
	server.EnumeratePhones(phones);
	Tap::Equal(phones, 1, "the module has one phone");
	RTelServer::TPhoneInfo info;
	r = server.GetPhoneInfo(0, info);
	RMobilePhone phone;
	if (r == KErrNone)
		r = phone.Open(server, info.iName);
	Tap::Equal(r, KErrNone, "open the phone");
	if (r == KErrNone) {
		TRequestStatus status;
		phone.Initialise(status);
		Tap::Equal(WaitFor(status), KErrNone, "start the phone");
		TestSim(phone);
		Tap::Equal(AnnounceReadySim(), KErrNone, "announce the ready SIM");
		TestMessageStore(phone);
		phone.Close();
	}
	server.Close();
	delete cleanup;
	return Tap::Finish();
}
