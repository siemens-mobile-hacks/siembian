#include <e32std.h>
#include "audioclient.h"
#include "isichannel.h"
#include "stopwatch.h"
#include "tap.h"
#include "tone_protocol.h"
#include "tonesequence.h"

const TInt KOwnerChannel = 40;
const TInt KForeignChannel = 41;
const TInt KToneMs = 1000;
const TInt KShortToneMs = 10;
const TInt KToleranceUs = 50000;
const TInt KToneTimeoutUs = 3000000;
const TInt KRepeatedMs = 600;
const TInt KKeysMs = 600;
const TInt KMaxNotes = 16;

typedef TBuf8<64> TFrame;

_LIT8(KHeader, "\x00\x02\x00\x00\x00\x14\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
	"\x01\x00\x00\x00\x00\x00\x01");
const TInt KLengthOffset = 26;
_LIT8(KStop, "\x00\x00");

// The unit of 10 ms and 100 units make one second.
_LIT8(KDspTone, "\x11\x0a\x12\xe8\x03\x00\x00\x41\x64\x0b");
_LIT8(KSoftwareTone, "\x11\x0a\x12\x88\x13\x00\x00\x41\x64\x0b");
_LIT8(KRepeatedNotes, "\x11\x0a\x05\x03\x60\x0a\x40\x0a\x06\x0b");
_LIT8(KKeys, "\x11\x0a\x0f\x04\x35\x1e\x04\x00\x0a\x04\x23\x14\x10\x0b");

// Pauses only, so the phone stays silent.
_LIT8(KEndlessPause, "\x11\x0a\x40\x00\x40\x0a\x0b");
_LIT8(KShortPause, "\x11\x0a\x40\x05\x40\x05\x0b");

_LIT8(KNoEnd, "\x11\x0a\x12\xe8\x03\x00\x00\x41\x64\x00");
_LIT8(KNoFrequency, "\x11\x0a\x12\x00\x00\x00\x00\x41\x64\x0b");
_LIT8(KTooHigh, "\x11\x0a\x12\xc0\x5d\x00\x00\x41\x64\x0b");
_LIT8(KOpenRepeat, "\x11\x0a\x05\x03\x60\x0a\x0b");
_LIT8(KEmptyRepeat, "\x11\x0a\x05\x03\x06\x60\x0a\x0b");
_LIT8(KUnknownKey, "\x11\x0a\x0f\x04\x45\x1e\x10\x0b");
_LIT8(KUnknownNote, "\x11\x0a\xff\x0a\x40\x0a\x0b");

struct TTune {
	const TDesC8* iCode;
	const char* iName;
};

class RTonePlayer : public RIsiChannel {
public:
	TInt Play(const TDesC8& aCode);
	TInt Stop();
	TInt WaitForEnd();
private:
	TInt CheckAnswer(TInt aResult, const TDesC8& aReply, TUint8 aMessage);
};

TInt RTonePlayer::CheckAnswer(TInt aResult, const TDesC8& aReply, TUint8 aMessage) {
	if (aResult != KErrNone)
		return aResult;
	if (aReply.Length() < EIsiData + 2 || aReply[EIsiMessage] != aMessage)
		return KErrCorrupt;
	return aReply[EIsiData] ? KErrAccessDenied : KErrNone;
}

TInt RTonePlayer::Play(const TDesC8& aCode) {
	TBuf8<64> data(KHeader);
	data.Append(0);
	data.Append(aCode);
	data[KLengthOffset + 1] = aCode.Length() + 1;
	while (data.Length() % 4 != 2)
		data.Append(0);
	TFrame reply;
	TInt r = Ask(KResourceTone, 1, ETonePlayReq, data, reply);
	return CheckAnswer(r, reply, ETonePlayResp);
}

TInt RTonePlayer::Stop() {
	TFrame reply;
	TInt r = Ask(KResourceTone, 2, EToneStopReq, KStop, reply);
	return CheckAnswer(r, reply, EToneStopResp);
}

TInt RTonePlayer::WaitForEnd() {
	TFrame reply;
	TInt r = ReceiveWithin(reply, KToneTimeoutUs);
	return CheckAnswer(r, reply, EToneEnded);
}

static TInt PlaySequence(RAudioClient& aChannel, const TDesC8& aCode) {
	TBuf8<32> sequence;
	sequence.Append(0);
	sequence.Append(aCode);
	TToneNote notes[KMaxNotes];
	TInt count = ToneSequence::Decode(sequence, notes, KMaxNotes);
	return count < 0 ? count : aChannel.PlayTone(notes, count);
}

// The time that the speaker takes to open and to close
static TInt SpeakerUs(RAudioClient& aChannel) {
	const TToneNote note = { 1000, 0, KShortToneMs, 0, 0 };
	TStopwatch stopwatch;
	TInt r = aChannel.PlayTone(&note, 1);
	TInt elapsedUs = stopwatch.ElapsedUs();
	Tap::Equal(r, KErrNone, "play a short tone");
	return elapsedUs - KShortToneMs * 1000;
}

static void TestDuration(RAudioClient& aChannel, const TDesC8& aCode, TInt aSpeakerUs, TInt aExpectedMs,
	const char* aName) {
	TStopwatch stopwatch;
	TInt r = PlaySequence(aChannel, aCode);
	TInt elapsedUs = stopwatch.ElapsedUs() - aSpeakerUs;
	TInt expectedUs = aExpectedMs * 1000;
	Tap::InRange(r == KErrNone ? elapsedUs : r, expectedUs - KToleranceUs, expectedUs + KToleranceUs, aName);
}

static void TestBadNotes(RAudioClient& aChannel) {
	const TToneNote good = { 1000, 0, 10, 0, 0 };
	const TToneNote high = { 24000, 0, 10, 0, 0 };
	const TToneNote empty = { 1000, 0, 0, 0, 0 };
	const TToneNote loop = { 1000, 0, 10, 2, 1 };
	Tap::Equal(aChannel.PlayTone(&good, 0), KErrArgument, "a tone without notes is refused");
	Tap::Equal(aChannel.PlayTone(&good, KToneMaxNotes + 1), KErrArgument, "too many notes are refused");
	Tap::Equal(aChannel.PlayTone(&good, 1, KToneMaxVolume + 1), KErrArgument, "too high volume is refused");
	Tap::Equal(aChannel.PlayTone(&high, 1), KErrArgument, "a note above the output rate is refused");
	Tap::Equal(aChannel.PlayTone(&empty, 1), KErrArgument, "a note without a duration is refused");
	Tap::Equal(aChannel.PlayTone(&loop, 1), KErrArgument, "a loop before the first note is refused");
}

// The channel closes with a tone on its way
static void TestClose(RAudioClient& aChannel, RAudioClient& aNext) {
	const TToneNote endless = { 1000, 0, KToneEndless, 0, 0 };
	const TToneNote note = { 1000, 0, 10, 0, 0 };
	const TToneSetup setup = { &endless, 1, 0 };
	TRequestStatus status;
	aChannel.RAudioStream::PlayTone(setup, status);
	Tap::Equal(aNext.PlayTone(&note, 1), KErrInUse, "a second tone is refused");
	Tap::Equal(aChannel.SetToneVolume(0), KErrNone, "change the volume of the tone");
	Tap::Check(status == KRequestPending, "an endless tone goes on");
	aChannel.Close();
	User::WaitForRequest(status);
	Tap::Equal(status.Int(), KErrCancel, "the close ends the tone");
	Tap::Equal(aNext.PlayTone(&note, 1), KErrNone, "a closed channel frees the tone");
}

static void TestBadTunes(RTonePlayer& aPlayer) {
	const TTune tunes[] = {
		{ &KNoEnd, "a tune without an end is refused" },
		{ &KNoFrequency, "a tone without a frequency is refused" },
		{ &KTooHigh, "a frequency above the output rate is refused" },
		{ &KOpenRepeat, "an open repeat is refused" },
		{ &KEmptyRepeat, "an empty repeat is refused" },
		{ &KUnknownKey, "an unknown key is refused" },
		{ &KUnknownNote, "an unknown note is refused" }
	};
	for (TUint i = 0; i < sizeof(tunes) / sizeof(tunes[0]); ++i)
		Tap::Equal(aPlayer.Play(*tunes[i].iCode), KErrAccessDenied, tunes[i].iName);
}

static void TestOwner(RTonePlayer& aPlayer, RTonePlayer& aForeign) {
	Tap::Equal(aPlayer.Play(KEndlessPause), KErrNone, "start an endless tune");
	Tap::Equal(aPlayer.Play(KShortPause), KErrAccessDenied, "a second tune is refused");
	Tap::Equal(aForeign.Stop(), KErrNone, "a foreign stop is answered");
	Tap::Equal(aPlayer.Play(KShortPause), KErrAccessDenied, "a foreign stop does not end the tune");
	Tap::Equal(aPlayer.Stop(), KErrNone, "the owner stops the tune");
	Tap::Equal(aPlayer.WaitForEnd(), KErrNone, "the end of a stopped tune is reported");

	Tap::Equal(aPlayer.Play(KEndlessPause), KErrNone, "start the endless tune again");
	aPlayer.Close();
	Tap::Equal(aPlayer.Open(KOwnerChannel), KErrNone, "open the channel of the owner again");
	Tap::Equal(aPlayer.Play(KShortPause), KErrNone, "a dead owner frees the tone");
	Tap::Equal(aPlayer.WaitForEnd(), KErrNone, "the end of a tune is reported");
}

static void TestProtocol() {
	RTonePlayer player;
	RTonePlayer foreign;
	TInt r = player.Open(KOwnerChannel);
	if (r == KErrNone)
		r = foreign.Open(KForeignChannel);
	Tap::Equal(r, KErrNone, "open the sessions");
	if (r != KErrNone)
		return;
	TestBadTunes(player);
	TestOwner(player, foreign);
	foreign.Close();
	player.Close();
}

GLDEF_C TInt E32Main() {
	TestProtocol();
	RAudioClient channel;
	RAudioClient second;
	TInt r = channel.Open();
	if (r == KErrNone)
		r = second.Open();
	Tap::Equal(r, KErrNone, "open two channels");
	if (r != KErrNone)
		return Tap::Finish();
	TestBadNotes(channel);
	TInt speakerUs = SpeakerUs(channel);
	TestDuration(channel, KDspTone, speakerUs, KToneMs, "a tone of the DSP lasts one second");
	TestDuration(channel, KSoftwareTone, speakerUs, KToneMs, "a software tone lasts one second");
	TestDuration(channel, KRepeatedNotes, speakerUs, KRepeatedMs, "the notes repeat three times");
	TestDuration(channel, KKeys, speakerUs, KKeysMs, "the keys and the pause take their time");
	TestClose(channel, second);
	second.Close();
	return Tap::Finish();
}
