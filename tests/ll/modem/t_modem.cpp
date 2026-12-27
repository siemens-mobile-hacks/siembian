#include <e32power.h>
#include "isichannel.h"
#include "tap.h"

const TInt KFirstChannel = 23;
const TInt KSecondChannel = 24;
const TInt KImeiDigits = 15;

const TUint8 KResourceCall = 0x01;
const TUint8 KResourceNetwork = 0x0A;
const TUint8 KResourceMtc = 0x15;
const TUint8 KResourcePhoneInfo = 0x1B;
const TUint8 KResourceGpds = 0x31;
const TUint8 KResourceSelfTest = 0x35;
const TUint8 KResourceSelfTestEpoc = 0x59;
const TUint8 KCommonMessage = 0xF0;

enum TMessage {
	ESerialNumberReq = 0x00,
	EEmergencyCheckReq = 0x28,
	ERegistrationReq = 0x00,
	EGpdsStatusReq = 0x19,
	ESelfTestReq = 0x00,
	ESelfTestStatusReq = 0x02,
	ESelfTestEpocReq = 0x42,
	EMtcStateReq = 0x01,
	EMtcStateQueryReq = 0x02,
	EMtcPowerOffReq = 0x03,
	EMtcShutdownSyncReq = 0x12
};

enum TMtcState {
	EMtcPowerOff = 0x00,
	EMtcNormal = 0x01,
	EMtcRfInactive = 0x0A
};

enum TMtcCause {
	EMtcOk = 0x00,
	EMtcNotAllowed = 0x02,
	EMtcNotSupported = 0x14
};

enum TRegistration {
	ENoServiceNotSearching = 0x05,
	ENoServiceNoSim = 0x06,
	ERadioOff = 0x08
};

typedef TBuf8<128> TFrame;

_LIT8(KPlainImei, "\x41");
_LIT8(KBatteryTest, "\x00\x00");
_LIT8(KDspVersionTest, "\x01\x00");
_LIT8(KDspTest, "\x02\x00");
_LIT8(KImeiTest, "\x04\x00");
_LIT8(KImeiHeader, "\x00\x01\x41\x14\x00\x10");

static TInt FirstByte(RIsiChannel& aChannel, TUint8 aResource, TUint8 aMessage, const TDesC8& aData, TInt aOffset = 0) {
	TFrame reply;
	TInt r = aChannel.Ask(aResource, 1, aMessage, aData, reply);
	if (r != KErrNone)
		return r;
	if (reply.Length() <= EIsiData + aOffset || reply[EIsiMessage] == KCommonMessage)
		return KErrCorrupt;
	return reply[EIsiData + aOffset];
}

static TBool IsImei(const TDesC8& aDigits) {
	TInt sum = 0;
	for (TInt i = 0; i < KImeiDigits; ++i) {
		TInt digit = aDigits[i] - '0';
		if (digit < 0 || digit > 9)
			return EFalse;
		if (i & 1)
			digit = digit * 2 / 10 + digit * 2 % 10;
		sum += digit;
	}
	return sum && sum % 10 == 0;
}

static void TestIdentity(RIsiChannel& aChannel) {
	TFrame reply;
	Tap::Equal(aChannel.Ask(KResourcePhoneInfo, 1, ESerialNumberReq, KPlainImei, reply), KErrNone, "ask for the IMEI");
	TPtrC8 data = RIsiChannel::Tail(reply, EIsiData);
	TBool complete = data.Length() == KImeiHeader().Length() + KImeiDigits + 1 &&
		data.Left(KImeiHeader().Length()) == KImeiHeader;
	Tap::Check(complete, "the answer has the IMEI");
	Tap::Check(complete && IsImei(data.Mid(KImeiHeader().Length())), "the IMEI has 15 digits and a right check digit");
}

static void TestSelfTests(RIsiChannel& aChannel) {
	Tap::Equal(FirstByte(aChannel, KResourceSelfTestEpoc, ESelfTestEpocReq, KBatteryTest), 0, "the battery test passes");
	Tap::Equal(FirstByte(aChannel, KResourceSelfTest, ESelfTestStatusReq, KDspVersionTest), 0, "the DSP version is read");
	Tap::Equal(FirstByte(aChannel, KResourceSelfTest, ESelfTestReq, KDspTest), 0, "the DSP test passes");
	Tap::Equal(FirstByte(aChannel, KResourceSelfTest, ESelfTestStatusReq, KImeiTest), 0, "the IMEI test passes");
}

static TInt EmergencyDigits(RIsiChannel& aChannel, const TDesC8& aNumber) {
	TInt size = (6 + 2 * aNumber.Length() + 3) & ~3;
	TBuf8<32> request;
	request.FillZ(2 + size);
	request[1] = 1;
	request[2] = 0x03;
	request[3] = size;
	request[7] = aNumber.Length();
	for (TInt i = 0; i < aNumber.Length(); ++i)
		request[9 + 2 * i] = aNumber[i];
	TInt isEmergency = FirstByte(aChannel, KResourceCall, EEmergencyCheckReq, request);
	return isEmergency == 1 ? FirstByte(aChannel, KResourceCall, EEmergencyCheckReq, request, 7) : isEmergency;
}

static void TestEmergencyNumbers(RIsiChannel& aChannel) {
	Tap::Equal(EmergencyDigits(aChannel, _L8("112")), 3, "112 is an emergency number");
	Tap::Equal(EmergencyDigits(aChannel, _L8("911")), 3, "911 is an emergency number");
	Tap::Equal(EmergencyDigits(aChannel, _L8("113")), 0, "113 is an ordinary number");
	Tap::Equal(EmergencyDigits(aChannel, _L8("11")), 0, "a part of an emergency number is an ordinary number");
}

static TInt SetState(RIsiChannel& aChannel, TMtcState aState) {
	TBuf8<2> data;
	data.FillZ(2);
	data[0] = aState;
	return FirstByte(aChannel, KResourceMtc, EMtcStateReq, data);
}

static TInt State(RIsiChannel& aChannel) {
	return FirstByte(aChannel, KResourceMtc, EMtcStateQueryReq, KNullDesC8);
}

static TInt Registration(RIsiChannel& aChannel) {
	return FirstByte(aChannel, KResourceNetwork, ERegistrationReq, KNullDesC8, 4);
}

static void TestOfflineMode(RIsiChannel& aChannel) {
	Tap::Equal(State(aChannel), EMtcNormal, "the phone starts in the normal state");
	TInt registration = Registration(aChannel);
	Tap::Check(registration == ENoServiceNotSearching || registration == ENoServiceNoSim, "there is no service");
	Tap::Equal(FirstByte(aChannel, KResourceGpds, EGpdsStatusReq, KNullDesC8), 0, "packet data is detached");

	Tap::Equal(SetState(aChannel, EMtcRfInactive), EMtcOk, "go offline");
	Tap::Equal(State(aChannel), EMtcRfInactive, "the phone is offline");
	Tap::Equal(Registration(aChannel), ERadioOff, "the network service reports that the radio is off");
	Tap::Equal(SetState(aChannel, EMtcPowerOff), EMtcNotSupported, "an unsupported state is refused");
	Tap::Equal(State(aChannel), EMtcRfInactive, "the refused state changes nothing");
	Tap::Equal(SetState(aChannel, EMtcNormal), EMtcOk, "go online");
	Tap::Equal(Registration(aChannel), registration, "the network service works again");
}

// The standby after a confirmed power off switches the phone off.
static TInt EnterStandby() {
	TInt r = Power::EnableWakeupEvents(EPwStandby);
	return r == KErrNone ? Power::PowerDown() : r;
}

// The last channel that asks for the power off owns it until it closes, and a confirmed one cannot be taken over.
static void TestShutdownOwner(RIsiChannel& aChannel) {
	RIsiChannel owner;
	TInt r = owner.Open(KSecondChannel);
	Tap::Equal(r, KErrNone, "open a second channel");
	if (r != KErrNone)
		return;
	_LIT8(KNoCause, "\x00\x00");
	Tap::Equal(FirstByte(aChannel, KResourceMtc, EMtcShutdownSyncReq, KNoCause), EMtcNotAllowed,
		"no confirmation without a power off");
	Tap::Equal(FirstByte(aChannel, KResourceMtc, EMtcPowerOffReq, KNoCause), EMtcOk, "ask for the power off");
	Tap::Equal(FirstByte(owner, KResourceMtc, EMtcPowerOffReq, KNoCause), EMtcOk, "another channel takes it over");
	Tap::Equal(FirstByte(aChannel, KResourceMtc, EMtcShutdownSyncReq, KNoCause), EMtcNotAllowed,
		"the first channel cannot confirm it any more");
	Tap::Equal(SetState(aChannel, EMtcNormal), EMtcNotAllowed, "another channel cannot cancel the power off");
	Tap::Equal(FirstByte(owner, KResourceMtc, EMtcShutdownSyncReq, KNoCause), EMtcOk, "confirm the power off");
	Tap::Equal(FirstByte(aChannel, KResourceMtc, EMtcPowerOffReq, KNoCause), EMtcNotAllowed,
		"a confirmed power off keeps its owner");
	Tap::Equal(State(aChannel), EMtcPowerOff, "the phone is going off");
	owner.Close();
	Tap::Equal(State(aChannel), EMtcNormal, "closing the channel of the owner cancels the power off");
	Tap::Equal(SetState(aChannel, EMtcNormal), EMtcOk, "the other channel controls the state again");
	Tap::Equal(EnterStandby(), KErrNone, "the standby does not switch the phone off");
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KFirstChannel);
	Tap::Equal(r, KErrNone, "open a channel to the services");
	if (r != KErrNone)
		return Tap::Finish();
	TestIdentity(channel);
	TestSelfTests(channel);
	TestEmergencyNumbers(channel);
	TestOfflineMode(channel);
	TestShutdownOwner(channel);
	channel.Close();
	return Tap::Finish();
}
