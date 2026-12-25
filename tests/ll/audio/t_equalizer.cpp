#include "isichannel.h"
#include "tap.h"

const TInt KChannel = 25;
const TUint8 KResourceMdaif = 0xF3;
const TUint8 KEffectsRequest = 0x51;
const TUint8 KEffectsReply = 0x52;
const TUint8 KCommonMessage = 0xF0;

const TInt KBypassSize = 10;
const TInt KConfigSize = 438;
const TInt KGainOffset = 300;
const TInt KBandStride = 24;
const TInt KLastBand = 4;

// Gains are floats, most significant byte first.
const TUint32 KUnity = 0x3F800000;
const TUint32 KLowest = 0x3E000000;
const TUint32 KHighest = 0x40800000;

typedef TBuf8<KConfigSize> TConfig;

static void SetGain(TConfig& aConfig, TInt aBand, TUint32 aGain) {
	for (TInt i = 0; i < 4; ++i)
		aConfig[KGainOffset + aBand * KBandStride + i] = aGain >> (24 - 8 * i);
}

static void CreateConfig(TConfig& aConfig) {
	aConfig.FillZ(KConfigSize);
	aConfig[5] = 2;
	aConfig[7] = 0x32;
	aConfig[8] = 0x01;
	aConfig[9] = 0x94;
	aConfig[411] = 0x33;
	aConfig[413] = 0x44;
	for (TInt i = 0; i <= KLastBand; ++i)
		SetGain(aConfig, i, KUnity);
}

static TInt Configure(RIsiChannel& aChannel, const TDesC8& aConfig) {
	TBuf8<64> reply;
	TInt r = aChannel.Ask(KResourceMdaif, 1, KEffectsRequest, aConfig, reply);
	return r == KErrNone ? reply[EIsiMessage] : r;
}

static void TestGains(RIsiChannel& aChannel) {
	TConfig config;
	CreateConfig(config);
	Tap::Equal(Configure(aChannel, config), KEffectsReply, "accept a flat curve");
	SetGain(config, 0, KLowest);
	SetGain(config, KLastBand, KHighest);
	Tap::Equal(Configure(aChannel, config), KEffectsReply, "accept the lowest and the highest gain");
	SetGain(config, KLastBand, KHighest + 1);
	Tap::Equal(Configure(aChannel, config), KCommonMessage, "a gain above the highest is refused");
	SetGain(config, KLastBand, KLowest - 1);
	Tap::Equal(Configure(aChannel, config), KCommonMessage, "a gain below the lowest is refused");
}

static void TestLayout(RIsiChannel& aChannel) {
	TConfig config;
	CreateConfig(config);
	config[411] = 0;
	Tap::Equal(Configure(aChannel, config), KCommonMessage, "a config without its second block is refused");
	CreateConfig(config);
	config.SetLength(KConfigSize - 1);
	Tap::Equal(Configure(aChannel, config), KCommonMessage, "a short config is refused");
	TBuf8<KBypassSize> bypass;
	bypass.FillZ(KBypassSize);
	Tap::Equal(Configure(aChannel, bypass), KEffectsReply, "switch the equalizer off");
}

GLDEF_C TInt E32Main() {
	RIsiChannel channel;
	TInt r = channel.Open(KChannel);
	Tap::Equal(r, KErrNone, "open a channel to the audio service");
	if (r != KErrNone)
		return Tap::Finish();
	TestGains(channel);
	TestLayout(channel);
	channel.Close();
	return Tap::Finish();
}
