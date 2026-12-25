#include "hostlink.h"
#include "isichannel.h"
#include "tap.h"

const TInt KChannel = 23;
const TUint8 KResourceAccessory = 0x1C;
const TUint8 KStateReq = 0x2D;
const TUint8 KStateResp = 0x2E;
const TUint8 KStateInd = 0x2F;
const TUint8 KNoAccessory = 0xFF;
const TUint8 KHeadset = 1;
const TInt KPlugTimeoutUs = 3000000;
const TInt KUnplugTimeoutUs = 4000000;
const TInt KCableReturnUs = 1000000;

_LIT8(KStateQuery, "\x00\x00");
_LIT8(KSubscription, "\x1c\x2f");

typedef TBuf8<64> TFrame;

struct TPlug {
	const char* iCommand;
	const char* iPlugged;
	const char* iUnplugged;
};

static const TPlug KHeadsets[] = {
	{ "ACCESSORY headset-stereo 2000", "a stereo headset is reported", "its removal is reported" },
	{ "ACCESSORY headset-mono 2000", "a mono headset is reported", "its removal is reported" }
};

static TInt ReadState(RIsiChannel& aChannel) {
	TFrame reply;
	TInt r = aChannel.Ask(KResourceAccessory, 1, KStateReq, KStateQuery, reply);
	if (r != KErrNone)
		return r;
	if (reply.Length() != EIsiData + 6 || reply[EIsiMessage] != KStateResp)
		return KErrCorrupt;
	return reply[EIsiData];
}

static TInt WaitForChange(RIsiChannel& aChannel, TInt aTimeoutUs) {
	TFrame indication;
	TInt r = aChannel.ReceiveWithin(indication, aTimeoutUs);
	if (r != KErrNone)
		return r;
	if (indication.Length() != EIsiData + 6 || indication[EIsiMessage] != KStateInd)
		return KErrCorrupt;
	return indication[EIsiData];
}

// The headset takes the place of the data cable, so the results wait until the cable is back.
static void TestHeadsets(RIsiChannel& aChannel) {
	for (TUint i = 0; i < sizeof(KHeadsets) / sizeof(KHeadsets[0]); ++i) {
		HostLink::Run(KHeadsets[i].iCommand);
		TInt plugged = WaitForChange(aChannel, KPlugTimeoutUs);
		TInt state = ReadState(aChannel);
		TInt unplugged = WaitForChange(aChannel, KUnplugTimeoutUs);
		User::After(KCableReturnUs);
		Tap::Equal(plugged, KHeadset, KHeadsets[i].iPlugged);
		Tap::Equal(state, KHeadset, "the state has the headset");
		Tap::Equal(unplugged, KNoAccessory, KHeadsets[i].iUnplugged);
	}
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KChannel);
	Tap::Equal(r, KErrNone, "open a channel to the accessory service");
	if (r != KErrNone)
		return Tap::Finish();
	Tap::Equal(channel.Subscribe(KSubscription), KErrNone, "subscribe to the changes");
	Tap::Equal(ReadState(channel), KNoAccessory, "a data cable is not a headset");
	if (HostLink::IsEmulator())
		TestHeadsets(channel);
	else
		Tap::Skip("headsets", "only the emulator can change the accessory");
	channel.Close();
	return Tap::Finish();
}
