#include <e32std.h>
#include "isichannel.h"
#include "mdaif_api.h"
#include "stopwatch.h"
#include "tap.h"
#include "testboard.h"

enum TMessage {
	EStreamReq = 0x32,
	EStreamResp = 0x33,
	EWriteReq = 0x34,
	EWriteResp = 0x35,
	ECommonMessage = 0xF0
};

enum TOperation {
	EStop = 1,
	EStart = 2
};

enum TRate {
	ERate44100 = 0x0100,
	ERate48000 = 0x0200
};

const TInt KPrimaryChannel = 62;
const TInt KSecondaryChannel = 63;
const TInt KForeignChannel = 61;
const TInt KFlatGain = 4096;
const TInt KRaisedGain = 8192;
const TInt KBufferFrames = KMdaifBufferSize / KMdaifBlockBytes * KMdaifChannelSamples;
const TInt KBufferTicks = KMdaifBufferSize / KMdaifBlockBytes * 5;
const TInt KQueuedWrites = 10;
const TInt KMeasuredWrites = 50;
const TInt KRateTolerancePercent = 3;
const TInt KDrainUs = 300000;
// One step of the 16-bit output: the DSP gets a signal, and the speaker stays silent.
const TInt32 KQuietSample = 256;

typedef TBuf8<64> TFrame;

struct TPlaybackCase {
	TRate iRate;
	TInt iRateHz;
	TInt iGain;
	const char* iStarts;
	const char* iSpeed;
	const char* iPosition;
};

static const TPlaybackCase KCases[] = {
	{ ERate48000, 48000, KFlatGain, "start at 48 kHz", "48 kHz plays at its rate", "48 kHz position" },
	{ ERate44100, 44100, KFlatGain, "start at 44.1 kHz", "44.1 kHz plays at its rate", "44.1 kHz position" },
	{ ERate48000, 48000, KRaisedGain, "start with the equalizer", "the equalizer keeps the rate", "equalizer position" }
};

class RMdaifDriver : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(_L("MdaifDriver"), TVersion(1, 0, 1), KNullUnit, NULL, NULL, EOwnerThread);
	}
	TInt Map(TInt aSlot, TUint32 aSize = KMdaifBufferSize) {
		TMdaifMap map = { KMdaifBufferBase, aSize, reinterpret_cast<TLinAddr*>(&iRing), 1 };
		return DoControl(aSlot == KMdaifSecondarySlot ? EMdaifMapSecondary : EMdaifMapPrimary, &map);
	}
	TInt MapDirectory() {
		TMdaifMap map = { KMdaifDirectory, sizeof(TMdaifDirectory), reinterpret_cast<TLinAddr*>(&iDirectory), 0 };
		return DoControl(EMdaifMap, &map);
	}
	TInt MapMedia() {
		TLinAddr ring;
		TMdaifMap map = { KMdaifBufferBase, KMdaifBufferSize, &ring, 1 };
		return DoControl(EMdaifMap, &map);
	}
	TUint32 Position() const {
		return iDirectory->iPosition;
	}
	TInt32* iRing;
private:
	const volatile TMdaifDirectory* iDirectory;
};

class RStream : public RIsiChannel {
public:
	TInt Control(TInt aSlot, TOperation aOperation, TRate aRate = ERate48000);
	TInt Write(TInt aSlot, TRate aRate = ERate48000, TInt aGain = KFlatGain);
	TInt WriteMany(TInt aSlot, TInt aCount, TRate aRate = ERate48000, TInt aGain = KFlatGain);
};

static void AppendWord(TDes8& aData, TInt aValue) {
	aData.Append(aValue >> 8);
	aData.Append(aValue & 0xFF);
}

// KErrNone when the operation is done, KErrAccessDenied when it is refused.
TInt RStream::Control(TInt aSlot, TOperation aOperation, TRate aRate) {
	TBuf8<14> data;
	AppendWord(data, aSlot);
	AppendWord(data, aOperation);
	AppendWord(data, 1);
	AppendWord(data, 3);
	AppendWord(data, aRate);
	AppendWord(data, 2);
	AppendWord(data, 0);
	TFrame reply;
	TInt r = Ask(KResourcePlayback, aOperation, EStreamReq, data, reply);
	if (r != KErrNone)
		return r;
	if (reply.Length() != EIsiData + 6 || reply[EIsiMessage] != EStreamResp)
		return KErrCorrupt;
	return reply[EIsiData + 3] ? KErrAccessDenied : KErrNone;
}

// Submits the whole ring. The answer means that the driver took the samples.
TInt RStream::Write(TInt aSlot, TRate aRate, TInt aGain) {
	TBuf8<24> data;
	AppendWord(data, aSlot);
	AppendWord(data, 0);
	AppendWord(data, 0);
	AppendWord(data, 0);
	AppendWord(data, 1);
	AppendWord(data, aRate);
	AppendWord(data, 0);
	if (aSlot == KMdaifPrimarySlot) {
		for (TInt i = 0; i < 5; ++i)
			AppendWord(data, aGain);
	}
	TFrame reply;
	TInt r = Ask(KResourcePlayback, 3, EWriteReq, data, reply);
	if (r != KErrNone)
		return r;
	switch (reply[EIsiMessage]) {
		case EWriteResp:
			return KErrNone;
		case KPlaybackDisconnected:
			return KErrDisconnected;
		case ECommonMessage:
			return KErrAccessDenied;
		default:
			return KErrCorrupt;
	}
}

TInt RStream::WriteMany(TInt aSlot, TInt aCount, TRate aRate, TInt aGain) {
	TInt r = KErrNone;
	for (TInt i = 0; i < aCount && r == KErrNone; ++i)
		r = Write(aSlot, aRate, aGain);
	return r;
}

static TBool MapBuffers(RMdaifDriver& aDriver, RMdaifDriver& aSecond, RStream& aStream) {
	Tap::Equal(aStream.Control(KMdaifPrimarySlot, EStart), KErrAccessDenied, "no start without a buffer");
	Tap::Equal(aDriver.Map(KMdaifPrimarySlot, KMdaifBufferSize / 2), KErrArgument, "a wrong buffer size is refused");
	Tap::Equal(aDriver.MapMedia(), KErrPermissionDenied, "the buffers of S60 are not for this server");
	TInt primary = aDriver.Map(KMdaifPrimarySlot);
	Tap::Equal(primary, KErrNone, "map the primary buffer");
	Tap::Equal(aSecond.Map(KMdaifPrimarySlot), KErrInUse, "the primary buffer has one owner");
	TInt secondary = aSecond.Map(KMdaifSecondarySlot);
	Tap::Equal(secondary, KErrNone, "map the secondary buffer");
	TInt directories = aDriver.MapDirectory();
	if (directories == KErrNone)
		directories = aSecond.MapDirectory();
	Tap::Equal(directories, KErrNone, "map the playback positions");
	if (primary != KErrNone || secondary != KErrNone || directories != KErrNone)
		return EFalse;
	for (TUint i = 0; i < KMdaifBufferSize / sizeof(TInt32); ++i) {
		TInt32 sample = i & 1 ? KQuietSample : -KQuietSample;
		aDriver.iRing[i] = sample;
		aSecond.iRing[i] = sample;
	}
	return ETrue;
}

static void TestRate(RMdaifDriver& aDriver, RStream& aStream, const TPlaybackCase& aCase) {
	TRate rate = aCase.iRate;
	Tap::Equal(aStream.Control(KMdaifPrimarySlot, EStart, rate), KErrNone, aCase.iStarts);
	TUint32 position = aDriver.Position();
	TInt r = aStream.WriteMany(KMdaifPrimarySlot, KQueuedWrites, rate, aCase.iGain);
	TStopwatch stopwatch;
	if (r == KErrNone)
		r = aStream.WriteMany(KMdaifPrimarySlot, KMeasuredWrites, rate, aCase.iGain);
	TInt elapsedUs = stopwatch.ElapsedUs();
	TInt expectedUs = TInt(TInt64(KMeasuredWrites) * KBufferFrames * 1000000 / aCase.iRateHz);
	TInt toleranceUs = expectedUs / 100 * KRateTolerancePercent;
	Tap::InRange(r == KErrNone ? elapsedUs : r, expectedUs - toleranceUs, expectedUs + toleranceUs, aCase.iSpeed);
	User::After(KDrainUs);
	Tap::Equal(aDriver.Position() - position, (KQueuedWrites + KMeasuredWrites) * KBufferTicks, aCase.iPosition);
	Tap::Equal(aStream.Write(KMdaifPrimarySlot, rate), KErrNone, "the playback goes on after an underrun");
	Tap::Equal(aStream.Control(KMdaifPrimarySlot, EStop, rate), KErrNone, "stop the playback");
}

static void TestOwner(RMdaifDriver& aDriver, RStream& aOwner) {
	RStream foreign;
	Tap::Equal(foreign.Open(KForeignChannel), KErrNone, "open a foreign session");
	Tap::Equal(aOwner.Control(KMdaifPrimarySlot, EStart), KErrNone, "the owner starts the playback");
	Tap::Equal(foreign.Control(KMdaifPrimarySlot, EStart), KErrAccessDenied, "a foreign start is refused");
	Tap::Equal(foreign.Write(KMdaifPrimarySlot), KErrAccessDenied, "a foreign write is refused");
	Tap::Equal(foreign.Control(KMdaifPrimarySlot, EStop), KErrAccessDenied, "a foreign stop is refused");
	Tap::Equal(aOwner.Write(KMdaifPrimarySlot, ERate44100), KErrAccessDenied, "a write at another rate is refused");
	Tap::Equal(aOwner.Write(KMdaifPrimarySlot, ERate48000, 0), KErrAccessDenied, "a write without gain is refused");
	Tap::Equal(aOwner.WriteMany(KMdaifPrimarySlot, KQueuedWrites), KErrNone, "the owner still plays");

	aOwner.Close();
	Tap::Equal(aOwner.Open(KPrimaryChannel), KErrNone, "open the channel of the owner again");
	Tap::Equal(aOwner.Write(KMdaifPrimarySlot), KErrAccessDenied, "a new session does not inherit the playback");
	Tap::Equal(foreign.Control(KMdaifPrimarySlot, EStart), KErrNone, "a dead owner frees the playback");
	Tap::Equal(foreign.WriteMany(KMdaifPrimarySlot, KQueuedWrites), KErrNone, "the next owner plays");

	aDriver.Close();
	Tap::Equal(foreign.Write(KMdaifPrimarySlot), KErrDisconnected, "the playback ends with its buffer");
	foreign.Close();
}

static void TestSecondary(RMdaifDriver& aSecond, RStream& aPrimary, RStream& aSecondary) {
	Tap::Equal(aSecondary.Control(KMdaifSecondarySlot, EStart), KErrAccessDenied, "no secondary playback alone");
	aPrimary.Control(KMdaifPrimarySlot, EStart, ERate44100);
	Tap::Equal(aPrimary.WriteMany(KMdaifPrimarySlot, 2, ERate44100), KErrNone, "the primary plays at 44.1 kHz");
	Tap::Equal(aSecondary.Control(KMdaifSecondarySlot, EStart), KErrAccessDenied, "no secondary playback at 44.1 kHz");
	aPrimary.Control(KMdaifPrimarySlot, EStop, ERate44100);

	aPrimary.Control(KMdaifPrimarySlot, EStart);
	Tap::Equal(aPrimary.WriteMany(KMdaifPrimarySlot, KQueuedWrites), KErrNone, "the primary plays at 48 kHz");
	// The E71 filters only the primary playback for its speaker.
	if (!TestBoard::IsEl71()) {
		Tap::Equal(aSecondary.Control(KMdaifSecondarySlot, EStart), KErrAccessDenied, "no secondary playback on the E71");
		aPrimary.Control(KMdaifPrimarySlot, EStop);
		return;
	}
	Tap::Equal(aSecondary.Control(KMdaifSecondarySlot, EStart), KErrNone, "start the secondary playback");
	TUint32 position = aSecond.Position();
	TInt r = KErrNone;
	for (TInt i = 0; i < KQueuedWrites && r == KErrNone; ++i) {
		r = aSecondary.Write(KMdaifSecondarySlot);
		if (r == KErrNone)
			r = aPrimary.Write(KMdaifPrimarySlot);
	}
	Tap::Equal(r, KErrNone, "both play together");
	User::After(KDrainUs);
	Tap::Equal(aSecond.Position() - position, KQueuedWrites * KBufferTicks, "the secondary playback has its own position");
	Tap::Equal(aSecondary.Control(KMdaifSecondarySlot, EStop), KErrNone, "stop the secondary playback");
	Tap::Equal(aPrimary.Write(KMdaifPrimarySlot), KErrNone, "the primary playback goes on");
	aPrimary.Control(KMdaifPrimarySlot, EStop);
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadLogicalDevice(_L("AAMdaifDriver.ldd"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the driver");
	RMdaifDriver driver;
	RMdaifDriver second;
	r = driver.Open();
	if (r == KErrNone)
		r = second.Open();
	Tap::Equal(r, KErrNone, "open the driver twice");
	RStream primary;
	RStream secondary;
	if (r == KErrNone)
		r = primary.Open(KPrimaryChannel);
	if (r == KErrNone)
		r = secondary.Open(KSecondaryChannel);
	Tap::Equal(r, KErrNone, "open the sessions");
	if (r != KErrNone)
		return Tap::Finish();

	if (!MapBuffers(driver, second, primary))
		return Tap::Finish();
	for (TUint i = 0; i < sizeof(KCases) / sizeof(KCases[0]); ++i)
		TestRate(driver, primary, KCases[i]);
	TestSecondary(second, primary, secondary);
	TestOwner(driver, primary);
	secondary.Close();
	primary.Close();
	second.Close();
	return Tap::Finish();
}
