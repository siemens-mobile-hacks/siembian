#include "devsound.h"
#include "tap.h"

const TInt KSecondUs = 1000000;
const TInt KStartUs = 250000;
const TInt KDigitUs = 300000;
const TInt KFramesPerSecond = 50;
const TInt KAmrFrameSamples = 160;
const TInt KSampleUs = 125;
const TInt KPcmBuffers = 6;
// A silent frame of the 12.2 kbit/s mode is this byte and zeros.
const TUint8 KAmr122Header = 0x3C;
const TInt KAmr122Bytes = 32;
static const TInt KAmrFrameBytes[] = { 13, 14, 16, 18, 20, 21, 27, 32 };
_LIT(KDie, "die");

struct TFormat {
	TInt iRateHz;
	TInt iRate;
	TInt iChannels;
	const char* iPlayed;
};

static const TFormat KFormats[] = {
	{ 48000, ERate48000Hz, 2, "48 kHz stereo plays to the end" },
	{ 8000, ERate8000Hz, 1, "8 kHz mono plays to the end" }
};

class TSoundUser : public MDevSoundObserver {
public:
	TSoundUser() : iDevice(NULL), iResult(KErrNone), iBytesLeft(0), iPauseAtBytes(0), iBuffersLeft(0),
		iRecordedBytes(0), iBadAmrFrames(0), iFinished(EFalse), iAmr(EFalse), iDieOnBuffer(EFalse) {
	}
	~TSoundUser() {
		delete iDevice;
	}
	void InitializeComplete(TInt aError) {
		Finish(aError);
	}
	void ToneFinished(TInt aError) {
		Finish(aError);
	}
	void BufferToBeFilled(CMMFBuffer* aBuffer);
	void PlayError(TInt aError) {
		Finish(aError);
	}
	void BufferToBeEmptied(CMMFBuffer* aBuffer);
	void RecordError(TInt aError) {
		Finish(aError);
	}
	void ConvertError(TInt aError) {
		Finish(aError);
	}
	void DeviceMessage(TUid, const TDesC8&) {
	}
	void SendEventToClient(const TMMFEvent&) {
	}
	TInt Wait();
	TInt OpenL(TMMFState aMode);
	TInt OpenL(const TFormat& aFormat, TInt aDurationMs);
	TInt OpenAmrL(TMMFState aMode);

	CMMFDevSound* iDevice;
	TInt iResult;
	TInt iBytesLeft;
	TInt iPauseAtBytes;
	TInt iBuffersLeft;
	TInt iRecordedBytes;
	TInt iBadAmrFrames;
	TBool iFinished;
	TBool iAmr;
	TBool iDieOnBuffer;

private:
	void Finish(TInt aError) {
		iResult = aError;
		iFinished = ETrue;
		CActiveScheduler::Stop();
	}
};

void TSoundUser::BufferToBeFilled(CMMFBuffer* aBuffer) {
	if (iDieOnBuffer)
		User::Exit(KErrNone);
	if (iPauseAtBytes && iBytesLeft <= iPauseAtBytes) {
		iPauseAtBytes = 0;
		return Finish(KErrNone);
	}
	TDes8& data = aBuffer->Data();
	TInt length = Min(iBytesLeft, data.MaxLength());
	data.SetLength(length);
	for (TInt i = 0; i < length; ++i) {
		if (iAmr)
			data[i] = (iBytesLeft - i) % KAmr122Bytes ? 0 : KAmr122Header;
		else
			data[i] = i & 1 ? (i & 64 ? 2 : TUint8(-2)) : 0;
	}
	iBytesLeft -= length;
	aBuffer->SetLastBuffer(iBytesLeft == 0);
	iDevice->PlayData();
}

void TSoundUser::BufferToBeEmptied(CMMFBuffer* aBuffer) {
	const TDes8& data = aBuffer->Data();
	iRecordedBytes += data.Length();
	if (iAmr) {
		TInt mode = data.Length() ? data[0] >> 3 : -1;
		if (mode < 0 || mode > 7 || data.Length() != KAmrFrameBytes[mode])
			++iBadAmrFrames;
	}
	if (--iBuffersLeft > 0)
		iDevice->RecordData();
	else
		Finish(KErrNone);
}

TInt TSoundUser::Wait() {
	while (!iFinished)
		CActiveScheduler::Start();
	iFinished = EFalse;
	return iResult;
}

TInt TSoundUser::OpenL(TMMFState aMode) {
	if (!iDevice)
		iDevice = CMMFDevSound::NewL();
	iDevice->InitializeL(*this, aMode);
	return Wait();
}

TInt TSoundUser::OpenL(const TFormat& aFormat, TInt aDurationMs) {
	TInt r = OpenL(EMMFStatePlaying);
	if (r != KErrNone)
		return r;
	TMMFCapabilities config = { aFormat.iRate, KEncodingPcm16, aFormat.iChannels, 4096 };
	iDevice->SetConfigL(config);
	iDevice->SetVolume(iDevice->MaxVolume() / 2);
	iBytesLeft = aFormat.iRateHz / 1000 * aDurationMs * aFormat.iChannels * 2;
	return KErrNone;
}

TInt TSoundUser::OpenAmrL(TMMFState aMode) {
	if (!iDevice)
		iDevice = CMMFDevSound::NewL();
	iAmr = ETrue;
	iDevice->InitializeL(*this, TFourCC(KAmr), aMode);
	return Wait();
}

static TInt ElapsedUs(const TTime& aStart) {
	TTime now;
	now.UniversalTime();
	return TInt(now.MicroSecondsFrom(aStart).Int64());
}

static void CheckDuration(const TTime& aStart, TInt aExpectedUs, const char* aName) {
	Tap::InRange(ElapsedUs(aStart), aExpectedUs / 100 * 95, aExpectedUs + KStartUs, aName);
}

static void TestPcmL() {
	for (TUint i = 0; i < sizeof(KFormats) / sizeof(KFormats[0]); ++i) {
		const TFormat& format = KFormats[i];
		TSoundUser user;
		Tap::Equal(user.OpenL(format, 1000), KErrNone, "open the sound device");
		TTime start;
		start.UniversalTime();
		user.iDevice->PlayInitL();
		Tap::Equal(user.Wait(), KErrUnderflow, format.iPlayed);
		CheckDuration(start, KSecondUs, "it takes one second");
		Tap::Equal(user.iDevice->SamplesPlayed(), format.iRateHz, "every sample is counted");
	}
}

static void TestAmrPlaybackL() {
	TSoundUser user;
	Tap::Equal(user.OpenAmrL(EMMFStatePlaying), KErrNone, "open the sound device for AMR");
	user.iBytesLeft = KFramesPerSecond * KAmr122Bytes;
	TTime start;
	start.UniversalTime();
	user.iDevice->PlayInitL();
	Tap::Equal(user.Wait(), KErrUnderflow, "AMR plays to the end");
	CheckDuration(start, KSecondUs, "every AMR frame takes its time");
	Tap::Equal(user.iDevice->SamplesPlayed(), KFramesPerSecond * KAmrFrameSamples, "every AMR frame is decoded");
}

// A sound that ended leaves the device free: the client may play or open it again without Stop.
static void TestReplayL() {
	TSoundUser user;
	user.OpenL(KFormats[0], 200);
	user.iDevice->PlayInitL();
	Tap::Equal(user.Wait(), KErrUnderflow, "play a short sound");
	Tap::Equal(user.OpenL(KFormats[0], 200), KErrNone, "open the device again after the end");
	user.iDevice->PlayInitL();
	Tap::Equal(user.Wait(), KErrUnderflow, "play the sound again");
}

static void TestPauseL() {
	TSoundUser user;
	user.OpenL(KFormats[0], 1000);
	user.iPauseAtBytes = user.iBytesLeft / 2;
	TTime start;
	start.UniversalTime();
	user.iDevice->PlayInitL();
	Tap::Equal(user.Wait(), KErrNone, "play a half of the sound");
	user.iDevice->Pause();
	User::After(KSecondUs / 4);
	TInt samples = user.iDevice->SamplesPlayed();
	User::After(KSecondUs / 4);
	Tap::Equal(user.iDevice->SamplesPlayed(), samples, "a paused sound stands still");
	user.iDevice->PlayInitL();
	Tap::Equal(user.Wait(), KErrUnderflow, "the other half plays after the pause");
	CheckDuration(start, KSecondUs * 3 / 2, "the pause adds its length");
	Tap::Equal(user.iDevice->SamplesPlayed(), KFormats[0].iRateHz, "the pause loses no sample");
}

static void TestTwoStreamsL() {
	TSoundUser first;
	TSoundUser second;
	first.OpenL(KFormats[0], 1000);
	second.OpenL(KFormats[1], 1000);
	TTime start;
	start.UniversalTime();
	first.iDevice->PlayInitL();
	second.iDevice->PlayInitL();
	TInt firstResult = first.Wait();
	TInt secondResult = second.Wait();
	Tap::Equal(firstResult, KErrUnderflow, "the first of two sounds plays to the end");
	Tap::Equal(secondResult, KErrUnderflow, "the second sound plays to the end");
	CheckDuration(start, KSecondUs, "they play at the same time");
}

static void TestTonesL() {
	TSoundUser sound;
	sound.OpenL(KFormats[0], 200);
	sound.iDevice->PlayInitL();
	sound.Wait();
	// The speaker is still closing after that sound, and must not cut the tone.
	TSoundUser user;
	Tap::Equal(user.OpenL(EMMFStateTonePlaying), KErrNone, "open the sound device for tones");
	user.iDevice->SetVolume(user.iDevice->MaxVolume() / 2);
	TTime start;
	start.UniversalTime();
	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 2));
	Tap::Equal(user.Wait(), KErrNone, "a tone ends");
	CheckDuration(start, KSecondUs / 2, "the tone has its length");
	start.UniversalTime();
	user.iDevice->PlayDualToneL(800, 1600, TTimeIntervalMicroSeconds(KSecondUs / 2));
	Tap::Equal(user.Wait(), KErrNone, "a dual tone ends");
	CheckDuration(start, KSecondUs / 2, "the dual tone has its length");
	user.iDevice->SetToneRepeats(1, TTimeIntervalMicroSeconds(KSecondUs / 5));
	start.UniversalTime();
	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 5));
	Tap::Equal(user.Wait(), KErrNone, "a repeated tone ends");
	CheckDuration(start, KSecondUs * 3 / 5, "the tone plays twice with a silence between");
	user.iDevice->SetToneRepeats(0, TTimeIntervalMicroSeconds(0));
	start.UniversalTime();
	user.iDevice->PlayDTMFStringL(_L("15#"));
	Tap::Equal(user.Wait(), KErrNone, "a string of digits ends");
	CheckDuration(start, 3 * KDigitUs, "every digit is played");

	sound.OpenL(KFormats[0], 200);
	sound.iDevice->PlayInitL();
	start.UniversalTime();
	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 2));
	Tap::Equal(user.Wait(), KErrNone, "a tone over a shorter sound ends");
	CheckDuration(start, KSecondUs / 2, "the end of the sound does not cut the tone");
	Tap::Equal(sound.Wait(), KErrUnderflow, "the sound under the tone plays to the end");

	TSoundUser other;
	other.OpenL(EMMFStateTonePlaying);
	start.UniversalTime();
	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 2));
	other.iDevice->PlayToneL(800, TTimeIntervalMicroSeconds(KSecondUs / 2));
	TInt userResult = user.Wait();
	TInt otherResult = other.Wait();
	Tap::Equal(userResult, KErrNone, "the first of two tones ends");
	Tap::Equal(otherResult, KErrNone, "the second tone ends");
	CheckDuration(start, KSecondUs, "the second tone waits for the first");

	sound.OpenL(KFormats[0], 2500);
	sound.iDevice->PlayInitL();
	start.UniversalTime();
	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 2));
	other.iDevice->PlayToneL(800, TTimeIntervalMicroSeconds(KSecondUs / 2));
	user.Wait();
	Tap::Equal(other.Wait(), KErrNone, "the second of two tones over a sound ends");
	CheckDuration(start, KSecondUs, "it does not wait for the end of the sound");
	Tap::Equal(sound.Wait(), KErrUnderflow, "the sound under both tones plays to the end");

	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 2));
	other.iDevice->PlayToneL(800, TTimeIntervalMicroSeconds(KSecondUs / 2));
	other.iDevice->Stop();
	Tap::Equal(user.Wait(), KErrNone, "a tone ends after a stop of the next one");
	user.iDevice->PlayToneL(1000, TTimeIntervalMicroSeconds(KSecondUs / 5));
	Tap::Equal(user.Wait(), KErrNone, "the stopped tone does not hold the speaker");
}

static void TestAmrRecordingL() {
	TSoundUser recorder;
	Tap::Equal(recorder.OpenAmrL(EMMFStateRecording), KErrNone, "open the sound device for AMR recording");
	TSoundUser player;
	player.OpenL(KFormats[0], 200);
	recorder.iBuffersLeft = 1;
	recorder.iDevice->RecordInitL();
	Tap::Equal(recorder.Wait(), KErrNone, "the first AMR frame arrives");
	player.iDevice->PlayInitL();
	Tap::Equal(player.Wait(), KErrInUse, "no playback during a recording");

	recorder.iBuffersLeft = KFramesPerSecond;
	TTime start;
	start.UniversalTime();
	recorder.iDevice->RecordData();
	Tap::Equal(recorder.Wait(), KErrNone, "record one second");
	CheckDuration(start, KSecondUs, "the frames come in real time");
	Tap::Equal(recorder.iBadAmrFrames, 0, "every frame has the length of its mode");
	Tap::Equal(recorder.iDevice->SamplesRecorded(), (KFramesPerSecond + 1) * KAmrFrameSamples, "every frame is counted");
	recorder.iDevice->Stop();

	player.OpenL(KFormats[0], 200);
	player.iDevice->PlayInitL();
	Tap::Equal(player.Wait(), KErrUnderflow, "playback works after the recording");
}

static void TestPcmRecordingL() {
	TSoundUser recorder;
	Tap::Equal(recorder.OpenL(EMMFStateRecording), KErrNone, "open the sound device for PCM recording");
	recorder.iBuffersLeft = 1;
	recorder.iDevice->RecordInitL();
	Tap::Equal(recorder.Wait(), KErrNone, "the first PCM buffer arrives");
	TInt firstBytes = recorder.iRecordedBytes;
	recorder.iBuffersLeft = KPcmBuffers;
	TTime start;
	start.UniversalTime();
	recorder.iDevice->RecordData();
	Tap::Equal(recorder.Wait(), KErrNone, "more PCM buffers arrive");
	CheckDuration(start, (recorder.iRecordedBytes - firstBytes) / 2 * KSampleUs, "the samples come in real time");
	Tap::Equal(recorder.iDevice->SamplesRecorded(), recorder.iRecordedBytes / 2, "every recorded sample is counted");
	recorder.iDevice->Stop();
}

// This process again, as a client that exits while the server waits for its buffer.
static void TestDeadClientL() {
	RProcess client;
	User::LeaveIfError(client.Create(RProcess().FileName(), KDie));
	TRequestStatus exited;
	client.Logon(exited);
	client.Resume();
	User::WaitForRequest(exited);
	Tap::Equal(client.ExitType(), EExitKill, "a client exits during playback");
	Tap::Equal(exited.Int(), KErrNone, "it was playing");
	client.Close();
	// The mixer refuses to record while any sound is left.
	TSoundUser user;
	user.OpenAmrL(EMMFStateRecording);
	user.iBuffersLeft = 1;
	user.iDevice->RecordInitL();
	Tap::Equal(user.Wait(), KErrNone, "the server has closed the sound of this client");
}

static void DieL() {
	TSoundUser user;
	User::LeaveIfError(user.OpenL(KFormats[0], 1000));
	user.iDieOnBuffer = ETrue;
	user.iDevice->PlayInitL();
	user.Wait();
	User::Leave(KErrGeneral);
}

static void TestDevSoundL() {
	// The first sound after the boot waits until Nokia's audio policy accepts a client, so it is not timed.
	TestReplayL();
	TestPcmL();
	TestAmrPlaybackL();
	TestPauseL();
	TestTwoStreamsL();
	TestTonesL();
	TestAmrRecordingL();
	TestPcmRecordingL();
	TestDeadClientL();
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	CActiveScheduler* scheduler = new CActiveScheduler;
	CActiveScheduler::Install(scheduler);
	TInt r;
	if (User::CommandLineLength()) {
		TRAP(r, DieL());
		return r;
	}
	TRAP(r, TestDevSoundL());
	Tap::Equal(r, KErrNone, "no call leaves");
	delete scheduler;
	delete cleanup;
	return Tap::Finish();
}
