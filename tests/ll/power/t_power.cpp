#include <e32std.h>
#include <hal.h>
#include "hostlink.h"
#include "isichannel.h"
#include "tap.h"

const TInt KChannel = 22;
const TUint8 KResourceEnergy = 0x17;
const TUint8 KResourceAccessory = 0x1C;
const TUint8 KResourceLights = 0x3A;
const TInt KBars = 7;
const TInt KStatusOffset = 5;
const TInt KBlinkUs = 500000;
const TInt KChargerTimeoutUs = 3000000;

enum TMessage {
	EPowerReq = 0x00,
	EChargingReq = 0x08,
	EBatteryReq = 0x0A,
	ELightsSettingsReq = 0x03,
	ELightsSettingsResp = 0x04,
	ELightsControlReq = 0x05,
	ELightsControlResp = 0x06,
	EVibraReq = 0x67,
	EVibraResp = 0x68
};

typedef TBuf8<64> TFrame;

struct TRequest {
	const TDesC8* iData;
	TUint8 iResult;
	const char* iName;
};

_LIT8(KBatteryMask, "\x03\x00");
_LIT8(KNoMask, "\x00\x00");
_LIT8(KPowerMask, "\x01\x00");
_LIT8(KChargingMask, "\x01\x00");
_LIT8(KOnBattery, "\x01\x01\x01\x00\x04\x00\x00");
_LIT8(KOnCharger, "\x01\x01\x01\x00\x04\x01\x00");
_LIT8(KNotCharging, "\x09\x01\x01\x13\x04\x01\x00");
_LIT8(KEnergyChanges, "\x17\x21");
_LIT8(KPowerSourceChanged, "\x21\x00\x01\x00\x00\x00\x00");
_LIT8(KBatteryState, "\x0b\x01\x02\x15\x04\x00\x00\x16\x04\x07");
_LIT8(KNoAnswer, "\x0b\x02\x00");

_LIT8(KDisplayOn, "\x01\x01\x00\x00\x00\x01\x03\x04\x05\x00");
_LIT8(KKeypadOff, "\x02\x02\x00\x00\x00\x00");
_LIT8(KKeypadOn, "\x02\x01\x00\x00\x00\x01\x04\x04\x05\x00");
_LIT8(KBlink, "\x80\x04\x00\x00\x00\x01\x06\x04\x01\x01");
_LIT8(KNotificationOff, "\x80\x02\x00\x00\x00\x00");
_LIT8(KNoBlinkTime, "\x80\x04\x00\x00\x00\x01\x06\x04\x00\x01");
_LIT8(KUnknownMode, "\x01\x07\x00\x00\x00\x00");
_LIT8(KMissingBlock, "\x01\x01\x00\x00\x00\x02\x03\x04\x05\x00");

_LIT8(KFullIntensity, "\x00\x02\x03\x04\x64\x00\x04\x04\x64\x00");
_LIT8(KMissingSetting, "\x00\x02\x03\x04\x64\x00");

_LIT8(KVibraStart, "\x40\x0a\x03\x00\x00\x00");
_LIT8(KVibraStop, "\x40\x00\x04\x00\x00\x00");
_LIT8(KVibraUnknown, "\x40\x0a\x09\x00\x00\x00");

static void TestBattery(RIsiChannel& aChannel) {
	TInt status = KErrNotFound;
	Tap::Equal(HAL::Get(HAL::EPowerBatteryStatus, status), KErrNone, "read the battery status");
	Tap::Check(status == HAL::EPowerBatteryStatus_Low || status == HAL::EPowerBatteryStatus_Good,
		"a running phone has a charged battery");

	TFrame reply;
	Tap::Equal(aChannel.Ask(KResourceEnergy, 1, EBatteryReq, KBatteryMask, reply), KErrNone, "ask the energy service");
	TInt bars = reply.Length() ? reply[reply.Length() - 1] : 0;
	TBuf8<11> expected(KBatteryState);
	expected[KStatusOffset] = status == HAL::EPowerBatteryStatus_Low ? 2 : 1;
	expected.Append(bars);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), expected, "the answer has the same status and seven bars");
	Tap::InRange(bars, 1, KBars, "at least one bar is left");
	aChannel.Ask(KResourceEnergy, 2, EBatteryReq, KNoMask, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KNoAnswer, "a request for nothing fails");
}

static void CheckPowerSource(RIsiChannel& aChannel, const TDesC8& aExpected, const char* aName) {
	TFrame reply;
	aChannel.Ask(KResourceEnergy, 3, EPowerReq, KPowerMask, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), aExpected, aName);
}

static void ChangeCharger(RIsiChannel& aChannel, const char* aCommand, const char* aName) {
	HostLink::Run(aCommand);
	TFrame indication;
	aChannel.ReceiveWithin(indication, KChargerTimeoutUs);
	Tap::Equal(RIsiChannel::Tail(indication, EIsiMessage), KPowerSourceChanged, aName);
}

static void TestCharger(RIsiChannel& aChannel) {
	TInt external = KErrNotFound;
	Tap::Equal(HAL::Get(HAL::EPowerExternal, external), KErrNone, "read the external power");
	if (!HostLink::IsEmulator()) {
		CheckPowerSource(aChannel, external ? KOnCharger() : KOnBattery(), "the services name the same power source");
		Tap::Skip("charger", "only the emulator can connect the charger");
		return;
	}
	Tap::Equal(external, 0, "no charger is connected");
	CheckPowerSource(aChannel, KOnBattery, "the phone runs on the battery");

	Tap::Equal(aChannel.Subscribe(KEnergyChanges), KErrNone, "subscribe to the changes");
	ChangeCharger(aChannel, "CHARGER on", "the charger is reported");
	CheckPowerSource(aChannel, KOnCharger, "the phone has external power");
	TFrame reply;
	aChannel.Ask(KResourceEnergy, 4, EChargingReq, KChargingMask, reply);
	Tap::Equal(RIsiChannel::Tail(reply, EIsiMessage), KNotCharging, "the battery is not charged");
	HAL::Get(HAL::EPowerExternal, external);
	Tap::Equal(external, 1, "the kernel sees the charger");

	ChangeCharger(aChannel, "CHARGER off", "its removal is reported");
	CheckPowerSource(aChannel, KOnBattery, "the phone runs on the battery again");
}

static void TestRequests(RIsiChannel& aChannel, TUint8 aResource, TUint8 aRequest, TUint8 aResponse,
	const TRequest* aRequests, TInt aCount) {
	for (TInt i = 0; i < aCount; ++i) {
		TFrame reply;
		TInt r = aChannel.Ask(aResource, 4, aRequest, *aRequests[i].iData, reply);
		if (r == KErrNone)
			r = reply.Length() > EIsiData && reply[EIsiMessage] == aResponse ? reply[EIsiData] : KErrCorrupt;
		Tap::Equal(r, aRequests[i].iResult, aRequests[i].iName);
	}
}

static void TestLights(RIsiChannel& aChannel) {
	const TRequest requests[] = {
		{ &KDisplayOn, 0, "light the display" },
		{ &KKeypadOn, 0, "light the keypad" },
		{ &KKeypadOff, 0, "switch the keypad light off" },
		{ &KNoBlinkTime, 1, "a blink without a time is refused" },
		{ &KUnknownMode, 1, "an unknown mode is refused" },
		{ &KMissingBlock, 1, "a request with a missing block is refused" },
		{ &KBlink, 0, "blink the notification light" }
	};
	TestRequests(aChannel, KResourceLights, ELightsControlReq, ELightsControlResp, requests,
		sizeof(requests) / sizeof(requests[0]));
	const TRequest settings[] = {
		{ &KFullIntensity, 0, "set the intensity of the lights" },
		{ &KMissingSetting, 1, "settings with a missing block are refused" }
	};
	TestRequests(aChannel, KResourceLights, ELightsSettingsReq, ELightsSettingsResp, settings,
		sizeof(settings) / sizeof(settings[0]));
	User::After(KBlinkUs);
	const TRequest off = { &KNotificationOff, 0, "stop the blinking" };
	TestRequests(aChannel, KResourceLights, ELightsControlReq, ELightsControlResp, &off, 1);
}

static void TestVibra(RIsiChannel& aChannel) {
	const TRequest requests[] = {
		{ &KVibraUnknown, 1, "an unknown vibrator operation is refused" },
		{ &KVibraStart, 0, "start the vibrator" },
		{ &KVibraStop, 0, "stop the vibrator" }
	};
	TestRequests(aChannel, KResourceAccessory, EVibraReq, EVibraResp, requests, sizeof(requests) / sizeof(requests[0]));
}

static void TestBrightness() {
	TInt original = 0;
	TInt brightest = 0;
	Tap::Equal(HAL::Get(HAL::EDisplayBrightness, original), KErrNone, "read the brightness");
	Tap::Equal(HAL::Get(HAL::EDisplayBrightnessMax, brightest), KErrNone, "read the highest brightness");
	Tap::Equal(HAL::Set(HAL::EDisplayBrightness, brightest + 1), KErrArgument, "a higher brightness is refused");
	Tap::Equal(HAL::Set(HAL::EDisplayBrightness, 0), KErrArgument, "zero brightness is refused");
	Tap::Equal(HAL::Set(HAL::EDisplayBrightness, original + 1), KErrNone, "change the brightness");
	TInt current = 0;
	HAL::Get(HAL::EDisplayBrightness, current);
	Tap::Equal(current, original + 1, "the brightness is kept");
	HAL::Set(HAL::EDisplayBrightness, original);
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KChannel);
	Tap::Equal(r, KErrNone, "open a channel to the services");
	if (r != KErrNone)
		return Tap::Finish();
	TestBattery(channel);
	TestCharger(channel);
	TestBrightness();
	TestLights(channel);
	TestVibra(channel);
	channel.Close();
	return Tap::Finish();
}
