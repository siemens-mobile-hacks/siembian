#include "isichannel.h"
#include "tap.h"

const TInt KChannel = 21;
const TInt KOtherChannel = 22;
const TInt KCodeSize = 11;
// A long number needs a free extension record, and the search reads every contact of the card.
const TInt KAnswerTimeoutUs = 60000000;

const TUint8 KResourceSecurity = 0x08;
const TUint8 KResourceSim = 0x09;
const TUint8 KVerifyRequest = 0x07;
const TUint8 KVerifyOk = 0x08;
const TUint8 KPin2Selector = 0x04;
const TUint8 KPhonebookRequest = 0xDC;
const TUint8 KBlockDelete = 0xDC;
const TUint8 KBlockInfo = 0xE4;
const TUint8 KBlockLocation = 0xFE;
const TUint8 KBlockSearch = 0xFF;
const TInt KStoredLocation = 1;
const TInt KNewContact = 0;
const TInt KStatusFromEnd = 4;
const TInt KBlockOffset = EIsiData + 2;

enum TBook {
	EContacts = 0xC8,
	EFixedNumbers = 0xDE
};

enum TService {
	EServiceRead = 0x0F,
	EServiceWrite = 0x10
};

enum TStatus {
	EOk = 0x01,
	EInvalidLocation = 0x2C,
	EDataNotAvailable = 0x24,
	EUpdateImpossible = 0x10
};

typedef TBuf8<300> TFrame;

struct TContact {
	const TDesC16* iName;
	const TDesC16* iNumber;
	const char* iTitle;
};

static void AppendText(TDes8& aData, const TDesC16& aText) {
	for (TInt i = 0; i <= aText.Length(); ++i) {
		TUint16 character = i < aText.Length() ? aText[i] : 0;
		aData.Append(character >> 8);
		aData.Append(character & 0xFF);
	}
}

static TInt Ask(RIsiChannel& aChannel, const TDesC8& aRequest, TDes8& aReply) {
	TInt r = aChannel.Send(KResourceSim, 1, KPhonebookRequest, aRequest);
	if (r == KErrNone)
		r = aChannel.ReceiveWithin(aReply, KAnswerTimeoutUs);
	if (r != KErrNone)
		return r;
	return aReply.Length() >= KBlockOffset + 8 ? aReply[aReply.Length() - KStatusFromEnd] : KErrCorrupt;
}

static TInt Write(RIsiChannel& aChannel, TBook aBook, TInt& aLocation, const TDesC16& aName, const TDesC16& aNumber) {
	TBuf8<120> request;
	request.FillZ(10);
	request[0] = EServiceWrite;
	request[1] = 1;
	request[3] = aBook;
	request[7] = aLocation;
	request[8] = aName.Length() + 1;
	request[9] = aNumber.Length() + 1;
	AppendText(request, aName);
	AppendText(request, aNumber);
	while ((request.Length() - 2) & 3)
		request.Append(0);
	request[5] = request.Length() - 2;
	TFrame reply;
	TInt status = Ask(aChannel, request, reply);
	if (status == EOk && reply[KBlockOffset + 1] == KBlockLocation)
		aLocation = reply[KBlockOffset + 7];
	return status;
}

static TInt Delete(RIsiChannel& aChannel, TBook aBook, TInt aLocation) {
	TBuf8<10> request;
	request.FillZ(10);
	request[0] = EServiceWrite;
	request[1] = 1;
	request[3] = KBlockDelete;
	request[5] = 8;
	request[7] = aBook;
	request[9] = aLocation;
	TFrame reply;
	return Ask(aChannel, request, reply);
}

static TInt Read(RIsiChannel& aChannel, TBook aBook, TInt aLocation, TDes8& aReply, TUint8 aBlock = KBlockLocation) {
	TBuf8<18> request;
	request.FillZ(18);
	request[0] = EServiceRead;
	request[1] = 2;
	request[3] = aBlock;
	request[5] = 8;
	request[7] = aBook;
	request[9] = aLocation;
	request[11] = KBlockInfo;
	request[13] = 8;
	request[14] = 1;
	request[17] = aBook;
	return Ask(aChannel, request, aReply);
}

static void CheckReply(TInt aStatus, const TDesC8& aReply, TBook aBook, TInt aLocation, const TDesC16& aName,
	const TDesC16& aNumber, const char* aTitle) {
	TBuf8<200> expected;
	expected.Append(aBook);
	expected.Append(aLocation);
	expected.Append(aName.Length() + 1);
	expected.Append(aNumber.Length() + 1);
	AppendText(expected, aName);
	AppendText(expected, aNumber);
	TBuf8<300> received;
	if (aStatus == EOk) {
		received.Append(aReply[KBlockOffset + 1]);
		received.Append(aReply.Mid(KBlockOffset + 5));
		received.SetLength(Min(received.Length(), expected.Length()));
	}
	Tap::Equal(received, expected, aTitle);
}

static void CheckContact(RIsiChannel& aChannel, TBook aBook, TInt aLocation, const TDesC16& aName,
	const TDesC16& aNumber, const char* aTitle) {
	TFrame reply;
	TInt status = Read(aChannel, aBook, aLocation, reply);
	CheckReply(status, reply, aBook, aLocation, aName, aNumber, aTitle);
}

_LIT8(KPin2, "1234");
_LIT16(KName, "Anna");
_LIT16(KNumber, "+491234567");
_LIT16(KEuroName, "Bank \x20AC[1]");
_LIT16(KShortNumber, "*100#");
_LIT16(KCyrillicName, "\x0410\x043D\x043D\x0430");
_LIT16(KLongNumber, "123456789012345678901234567890123456789012345678");
_LIT16(KWrongNumber, "12x4");

// tests/host/src/simStorage.ts puts this contact on the card.
_LIT16(KStoredName, "\x0416\x0443\x043A");
_LIT16(KStoredNumber, "+491234567890");

static void TestContacts(RIsiChannel& aChannel) {
	const TContact contacts[] = {
		{ &KName, &KNumber, "a contact with an international number" },
		{ &KEuroName, &KShortNumber, "a name with characters of the GSM extension table" },
		{ &KCyrillicName, &KNumber, "a Cyrillic name" },
		{ &KName, &KLongNumber, "a number that continues in two extension records" }
	};
	for (TUint i = 0; i < sizeof(contacts) / sizeof(contacts[0]); ++i) {
		const TContact& contact = contacts[i];
		TInt location = KNewContact;
		TInt status = Write(aChannel, EContacts, location, *contact.iName, *contact.iNumber);
		Tap::Equal(status, EOk, "write a contact");
		if (status != EOk)
			continue;
		CheckContact(aChannel, EContacts, location, *contact.iName, *contact.iNumber, contact.iTitle);
		Tap::Equal(Delete(aChannel, EContacts, location), EOk, "delete the contact");
	}
}

static void TestChanges(RIsiChannel& aChannel) {
	TInt first = KNewContact;
	TInt second = KNewContact;
	Tap::Equal(Write(aChannel, EContacts, first, KName, KNumber), EOk, "write a contact");
	Tap::Equal(Write(aChannel, EContacts, second, KCyrillicName, KShortNumber), EOk, "write another contact");
	Tap::Check(first != second, "the contacts have their own places");
	Tap::Equal(Write(aChannel, EContacts, first, KEuroName, KShortNumber), EOk, "replace the first contact");
	CheckContact(aChannel, EContacts, first, KEuroName, KShortNumber, "the first contact has the new text");
	Tap::Equal(Write(aChannel, EContacts, first, KName, KWrongNumber), EUpdateImpossible,
		"a number with a letter is refused");
	CheckContact(aChannel, EContacts, first, KEuroName, KShortNumber, "the refused change keeps the contact");
	Tap::Equal(Delete(aChannel, EContacts, first), EOk, "delete the first contact");
	TFrame reply;
	Tap::Equal(Read(aChannel, EContacts, first, reply), EDataNotAvailable, "the first contact is gone");
	CheckContact(aChannel, EContacts, second, KCyrillicName, KShortNumber, "the second contact stays");
	TInt status = Read(aChannel, EContacts, KStoredLocation, reply, KBlockSearch);
	CheckReply(status, reply, EContacts, second, KCyrillicName, KShortNumber, "the search goes past the empty place");
	Tap::Equal(Delete(aChannel, EContacts, second), EOk, "delete the second contact");
	Tap::Equal(Read(aChannel, EContacts, 255, reply), EInvalidLocation, "a place outside the card is refused");
}

static TInt VerifyPin2(RIsiChannel& aChannel) {
	TBuf8<1 + 2 * KCodeSize> data;
	data.Append(KPin2Selector);
	data.Append(KPin2);
	data.AppendFill(0, data.MaxLength() - data.Length());
	TFrame reply;
	TInt r = aChannel.Ask(KResourceSecurity, 1, KVerifyRequest, data, reply);
	return r == KErrNone ? reply[EIsiMessage] : r;
}

// The numbers that the phone may call if the owner of the card limits the calls.
static void TestFixedNumbers(RIsiChannel& aChannel) {
	TInt location = KNewContact;
	Tap::Equal(Write(aChannel, EFixedNumbers, location, KName, KNumber), EUpdateImpossible,
		"no fixed number without the second PIN");
	Tap::Equal(VerifyPin2(aChannel), KVerifyOk, "verify the second PIN");
	Tap::Equal(Write(aChannel, EFixedNumbers, location, KName, KNumber), EOk, "write a fixed number");
	CheckContact(aChannel, EFixedNumbers, location, KName, KNumber, "read the fixed number");

	RIsiChannel other;
	TInt r = other.Open(KOtherChannel);
	Tap::Equal(r, KErrNone, "open another channel");
	if (r == KErrNone)
		Tap::Equal(Delete(other, EFixedNumbers, location), EUpdateImpossible, "the second PIN is valid for one channel");
	other.Close();
	Tap::Equal(Delete(aChannel, EFixedNumbers, location), EOk, "delete the fixed number");
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KChannel);
	Tap::Equal(r, KErrNone, "open a channel to the SIM service");
	if (r != KErrNone)
		return Tap::Finish();
	CheckContact(channel, EContacts, KStoredLocation, KStoredName, KStoredNumber,
		"read a contact that another phone wrote");
	TestContacts(channel);
	TestChanges(channel);
	TestFixedNumbers(channel);
	channel.Close();
	return Tap::Finish();
}
