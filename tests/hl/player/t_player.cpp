#include "audioplayer.h"
#include "tap.h"

const TInt KSecondUs = 1000000;
const TInt KTrackUs = 3 * KSecondUs;
const TInt KDurationToleranceUs = 100000;
const TInt KStartUs = 300000;

struct TTrack {
	const TText* iFile;
	const char* iOpened;
	const char* iPlayed;
};

static const TTrack KTracks[] = {
	{ _S("Z:\\tests\\tone.mp3"), "open an MP3 file", "the MP3 file plays to the end" },
	{ _S("Z:\\tests\\tone.wav"), "open a WAV file", "the WAV file plays to the end" },
	{ _S("Z:\\tests\\tone.mid"), "open a MIDI file", "the MIDI file plays to the end" }
};

class TListener : public MMdaAudioPlayerCallback {
public:
	void MapcInitComplete(TInt aError, const TTimeIntervalMicroSeconds&) {
		Finish(aError);
	}
	void MapcPlayComplete(TInt aError) {
		Finish(aError);
	}
	TInt Wait() {
		CActiveScheduler::Start();
		return iResult;
	}

private:
	void Finish(TInt aError) {
		iResult = aError;
		CActiveScheduler::Stop();
	}
	TInt iResult;
};

static TInt ElapsedUs(const TTime& aStart) {
	TTime now;
	now.UniversalTime();
	return TInt(now.MicroSecondsFrom(aStart).Int64());
}

static TInt PositionUs(CMdaAudioPlayerUtility& aPlayer) {
	TTimeIntervalMicroSeconds position;
	TInt r = aPlayer.GetPosition(position);
	return r == KErrNone ? TInt(position.Int64()) : r;
}

// The first sound after the boot waits until Nokia's audio policy accepts a client, so it is not timed.
static void PlayFirstSoundL() {
	TListener listener;
	CMdaAudioPlayerUtility* player =
		CMdaAudioPlayerUtility::NewFilePlayerL(TPtrC(KTracks[0].iFile), listener, 0, 0);
	User::LeaveIfError(listener.Wait());
	player->SetVolume(player->MaxVolume() / 2);
	player->Play();
	User::After(KSecondUs);
	player->Stop();
	delete player;
}

static void TestTrackL(const TTrack& aTrack) {
	TListener listener;
	CMdaAudioPlayerUtility* player =
		CMdaAudioPlayerUtility::NewFilePlayerL(TPtrC(aTrack.iFile), listener, 0, 0);
	TInt r = listener.Wait();
	Tap::Equal(r, KErrNone, aTrack.iOpened);
	if (r == KErrNone) {
		TInt durationUs = TInt(player->Duration().Int64());
		Tap::InRange(durationUs, KTrackUs - KDurationToleranceUs, KTrackUs + KDurationToleranceUs, "the duration is right");
		player->SetVolume(player->MaxVolume() / 2);
		TTime start;
		start.UniversalTime();
		player->Play();
		r = listener.Wait();
		TInt elapsedUs = ElapsedUs(start);
		Tap::Equal(r, KErrNone, aTrack.iPlayed);
		Tap::InRange(elapsedUs, durationUs - KDurationToleranceUs, durationUs + KStartUs, "it plays in real time");
	}
	delete player;
}

static void TestControlL(const TTrack& aTrack) {
	TListener listener;
	CMdaAudioPlayerUtility* player =
		CMdaAudioPlayerUtility::NewFilePlayerL(TPtrC(aTrack.iFile), listener, 0, 0);
	TInt r = listener.Wait();
	Tap::Equal(r, KErrNone, aTrack.iOpened);
	User::LeaveIfError(r);
	player->SetVolume(player->MaxVolume() / 2);
	TTime start;
	start.UniversalTime();
	player->Play();
	User::After(KSecondUs);
	Tap::Equal(player->Pause(), KErrNone, "pause");
	TInt elapsedUs = ElapsedUs(start);
	TInt positionUs = PositionUs(*player);
	Tap::InRange(positionUs, elapsedUs - KStartUs, elapsedUs, "the position follows the sound");
	User::After(KSecondUs / 2);
	Tap::Equal(PositionUs(*player), positionUs, "a paused player keeps its position");
	player->Play();
	Tap::Equal(listener.Wait(), KErrNone, "the rest plays after the pause");

	player->SetPosition(TTimeIntervalMicroSeconds(2 * KSecondUs));
	start.UniversalTime();
	player->Play();
	Tap::Equal(listener.Wait(), KErrNone, "play from a position");
	Tap::InRange(ElapsedUs(start), KSecondUs - KDurationToleranceUs, KSecondUs + KStartUs, "only the end plays");

	player->Play();
	User::After(KSecondUs / 2);
	start.UniversalTime();
	player->SetPosition(TTimeIntervalMicroSeconds(2 * KSecondUs));
	Tap::Equal(listener.Wait(), KErrNone, "play on after a jump");
	Tap::InRange(ElapsedUs(start), KSecondUs - KDurationToleranceUs, KSecondUs + KStartUs, "the jump skips the middle");

	player->Play();
	User::After(KSecondUs / 2);
	player->Stop();
	start.UniversalTime();
	player->Play();
	User::After(KSecondUs / 2);
	positionUs = PositionUs(*player);
	elapsedUs = ElapsedUs(start);
	Tap::InRange(positionUs, elapsedUs - KStartUs, elapsedUs, "a stopped player starts again from the beginning");
	delete player;
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	CActiveScheduler* scheduler = new CActiveScheduler;
	CActiveScheduler::Install(scheduler);
	TRAPD(r, PlayFirstSoundL());
	for (TUint i = 0; i < sizeof(KTracks) / sizeof(KTracks[0]) && r == KErrNone; ++i)
		TRAP(r, TestTrackL(KTracks[i]));
	for (TUint i = 0; i < sizeof(KTracks) / sizeof(KTracks[0]) && r == KErrNone; ++i)
		TRAP(r, TestControlL(KTracks[i]));
	Tap::Equal(r, KErrNone, "no call leaves");
	delete scheduler;
	delete cleanup;
	return Tap::Finish();
}
