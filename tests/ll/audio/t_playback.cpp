#include <e32std.h>
#include "audioclient.h"
#include "stopwatch.h"
#include "tap.h"
#include "testboard.h"

const TInt KRaisedGainQ12 = 2 * KEqualizerUnityQ12;
const TInt KBufferFrames = KPcmWriteBlocks * KPcmBlockFrames;
const TInt KQueuedWrites = 10;
const TInt KMeasuredWrites = 50;
const TInt KRateTolerancePercent = 3;
const TInt KDrainUs = 300000;
// One step of the 16-bit output: the DSP gets a signal, and the speaker stays silent.
const TInt32 KQuietSample = 256;

struct TPlaybackCase {
	TInt iRateHz;
	TInt iGainQ12;
	const char* iStarts;
	const char* iSpeed;
	const char* iPosition;
};

static const TPlaybackCase KCases[] = {
	{ 48000, KEqualizerUnityQ12, "start at 48 kHz", "48 kHz plays at its rate", "48 kHz position" },
	{ 44100, KEqualizerUnityQ12, "start at 44.1 kHz", "44.1 kHz plays at its rate", "44.1 kHz position" },
	{ 48000, KRaisedGainQ12, "start with the equalizer", "the equalizer keeps the rate", "equalizer position" }
};

class RPlayer : public RAudioClient {
public:
	TInt Open();
	TInt WriteMany(TInt aCount, TInt aGainQ12 = KEqualizerUnityQ12);
	TUint32 PlayedBlocks() const {
		return iBuffer->iPlayedBlocks;
	}
private:
	TAudioStreamBuffer* iBuffer;
};

TInt RPlayer::Open() {
	TInt r = RAudioClient::Open();
	if (r == KErrNone)
		r = MapBuffer(iBuffer);
	if (r != KErrNone)
		return r;
	for (TInt i = 0; i < KPcmWriteBlocks * KPcmBlockWords; ++i)
		iBuffer->iSamples[i] = i & 1 ? KQuietSample : -KQuietSample;
	return KErrNone;
}

TInt RPlayer::WriteMany(TInt aCount, TInt aGainQ12) {
	TInt r = KErrNone;
	for (TInt i = 0; i < aCount && r == KErrNone; ++i)
		r = Write(aGainQ12);
	return r;
}

static void TestRate(RPlayer& aPlayer, const TPlaybackCase& aCase) {
	Tap::Equal(aPlayer.StartPlayback(aCase.iRateHz), KErrNone, aCase.iStarts);
	TUint32 position = aPlayer.PlayedBlocks();
	TInt r = aPlayer.WriteMany(KQueuedWrites, aCase.iGainQ12);
	TStopwatch stopwatch;
	if (r == KErrNone)
		r = aPlayer.WriteMany(KMeasuredWrites, aCase.iGainQ12);
	TInt elapsedUs = stopwatch.ElapsedUs();
	TInt expectedUs = TInt(TInt64(KMeasuredWrites) * KBufferFrames * 1000000 / aCase.iRateHz);
	TInt toleranceUs = expectedUs / 100 * KRateTolerancePercent;
	Tap::InRange(r == KErrNone ? elapsedUs : r, expectedUs - toleranceUs, expectedUs + toleranceUs, aCase.iSpeed);
	User::After(KDrainUs);
	TInt blocks = (KQueuedWrites + KMeasuredWrites) * KPcmWriteBlocks;
	Tap::Equal(aPlayer.PlayedBlocks() - position, blocks, aCase.iPosition);
	Tap::Equal(aPlayer.Write(aCase.iGainQ12), KErrNone, "the playback goes on after an underrun");
	Tap::Equal(aPlayer.Stop(), KErrNone, "stop the playback");
}

static void TestArguments(RPlayer& aPlayer) {
	Tap::Equal(aPlayer.Write(), KErrNotReady, "no write before the start");
	Tap::Equal(aPlayer.StartPlayback(32000), KErrArgument, "an unknown rate is refused");
	Tap::Equal(aPlayer.StartPlayback(48000, EFalse, KSpeakerMaxVolume + 1), KErrArgument, "too high volume is refused");
	Tap::Equal(aPlayer.StartPlayback(48000), KErrNone, "start after refused starts");
	Tap::Equal(aPlayer.Write(KEqualizerMinQ12 - 1), KErrArgument, "too low gain is refused");
	Tap::Equal(aPlayer.Write(KEqualizerMaxQ12 + 1), KErrArgument, "too high gain is refused");
	Tap::Equal(aPlayer.WriteMany(KQueuedWrites), KErrNone, "play after refused writes");
	Tap::Equal(aPlayer.SetVolume(KSpeakerMaxVolume + 1), KErrArgument, "too high volume of a playback is refused");
	Tap::Equal(aPlayer.Stop(), KErrNone, "stop the playback");
}

static void TestOverlay(RPlayer& aPrimary, RPlayer& aOverlay) {
	Tap::Equal(aOverlay.StartPlayback(48000, ETrue), KErrInUse, "no overlay alone");
	aPrimary.StartPlayback(44100);
	Tap::Equal(aPrimary.WriteMany(2), KErrNone, "the primary plays at 44.1 kHz");
	Tap::Equal(aOverlay.StartPlayback(48000, ETrue), KErrNotSupported, "no overlay at 44.1 kHz");
	aPrimary.Stop();

	aPrimary.StartPlayback(48000);
	Tap::Equal(aPrimary.WriteMany(KQueuedWrites), KErrNone, "the primary plays at 48 kHz");
	// The E71 filters only the primary playback for its speaker.
	if (!TestBoard::IsEl71()) {
		Tap::Equal(aOverlay.StartPlayback(48000, ETrue), KErrNotSupported, "no overlay on the E71");
		aPrimary.Stop();
		return;
	}
	Tap::Equal(aOverlay.StartPlayback(48000, ETrue), KErrNone, "start the overlay");
	TUint32 position = aOverlay.PlayedBlocks();
	TInt r = KErrNone;
	for (TInt i = 0; i < KQueuedWrites && r == KErrNone; ++i) {
		r = aOverlay.Write();
		if (r == KErrNone)
			r = aPrimary.Write();
	}
	Tap::Equal(r, KErrNone, "both play together");
	User::After(KDrainUs);
	Tap::Equal(aOverlay.PlayedBlocks() - position, KQueuedWrites * KPcmWriteBlocks, "the overlay has its own position");
	Tap::Equal(aOverlay.Stop(), KErrNone, "stop the overlay");
	Tap::Equal(aPrimary.Write(), KErrNone, "the primary playback goes on");
	aPrimary.Stop();
}

// The channel closes with a write on its way
static void TestClose(RPlayer& aPlayer, RPlayer& aNext) {
	Tap::Equal(aPlayer.StartPlayback(48000), KErrNone, "start a playback to abandon");
	Tap::Equal(aNext.StartPlayback(48000), KErrInUse, "the speaker has one mixer");
	Tap::Equal(aNext.StartCapture(KAudioCapturePcm), KErrInUse, "no capture during a playback");
	aPlayer.WriteMany(KQueuedWrites);
	TPcmEffects effects = { { KEqualizerUnityQ12, KEqualizerUnityQ12, KEqualizerUnityQ12, KEqualizerUnityQ12,
		KEqualizerUnityQ12 }, EFalse, EFalse };
	TRequestStatus status;
	aPlayer.RAudioStream::Write(effects, status);
	aPlayer.Close();
	User::WaitForRequest(status);
	Tap::Check(status == KErrCancel || status == KErrNone, "the close ends the write");
	Tap::Equal(aNext.StartPlayback(48000), KErrNone, "a closed channel frees the speaker");
	Tap::Equal(aNext.WriteMany(KQueuedWrites), KErrNone, "the next channel plays");
}

GLDEF_C TInt E32Main() {
	RPlayer player;
	RPlayer second;
	TInt r = player.Open();
	if (r == KErrNone)
		r = second.Open();
	Tap::Equal(r, KErrNone, "open two channels");
	if (r != KErrNone)
		return Tap::Finish();
	TestArguments(player);
	for (TUint i = 0; i < sizeof(KCases) / sizeof(KCases[0]); ++i)
		TestRate(player, KCases[i]);
	TestOverlay(player, second);
	TestClose(player, second);
	second.Close();
	return Tap::Finish();
}
