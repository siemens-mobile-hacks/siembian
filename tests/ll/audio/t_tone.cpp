#include <e32std.h>
#include "isichannel.h"
#include "stopwatch.h"
#include "tap.h"
#include "tone_protocol.h"

const TInt KForeignChannel = 41;
const TInt KToneMs = 1000;
const TInt KEndToleranceUs = 150000;
const TInt KToneTimeoutUs = 3000000;
const TInt KRepeatedMs = 600;
const TInt KKeysMs = 600;
const TInt KFrameUs = TStopwatch::KFrameNumeratorUs / TStopwatch::KFrameDenominator;

typedef TBuf8<64> TFrame;

_LIT8(KHeader, "\x00\x02\x00\x00\x00\x14\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
	"\x01\x00\x00\x00\x00\x00\x01\x00");
const TInt KLengthOffset = 26;
_LIT8(KStop, "\x00\x00");

// The unit of 10 ms and 100 units make one second.
_LIT8(KDspTone, "\x11\x0a\x12\xe8\x03\x00\x00\x41\x64\x0b");
_LIT8(KSoftwareTone, "\x11\x0a\x12\x88\x13\x00\x00\x41\x64\x0b");
_LIT8(KEndlessTone, "\x11\x0a\x12\xe8\x03\x00\x00\x41\x00\x0b");
_LIT8(KRepeatedNotes, "\x11\x0a\x05\x03\x60\x0a\x40\x0a\x06\x0b");
_LIT8(KKeys, "\x11\x0a\x0f\x04\x35\x1e\x04\x00\x0a\x04\x23\x14\x10\x0b");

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

// The volume is zero, so the phone stays silent.
TInt RTonePlayer::Play(const TDesC8& aCode) {
	TBuf8<64> data(KHeader);
	data.Append(aCode);
	data[KLengthOffset + 1] = aCode.Length() + 1;
	while (data.Length() % 4 != 2)
		data.Append(0);
	TFrame reply;
	TInt r = Ask(KResourceTone, 1, ESimbaTonePlay, data, reply);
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

static void TestDuration(RTonePlayer& aPlayer, const TDesC8& aCode, TInt aExpectedMs, const char* aStarts,
	const char* aEnds) {
	Tap::Equal(aPlayer.Play(aCode), KErrNone, aStarts);
	TStopwatch stopwatch;
	TInt r = aPlayer.WaitForEnd();
	TInt elapsedUs = stopwatch.ElapsedUs();
	TInt expectedUs = aExpectedMs * 1000;
	Tap::InRange(r == KErrNone ? elapsedUs : r, expectedUs - KFrameUs, expectedUs + KEndToleranceUs, aEnds);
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
	Tap::Equal(aPlayer.Play(KEndlessTone), KErrNone, "start an endless tone");
	Tap::Equal(aPlayer.Play(KDspTone), KErrAccessDenied, "a second tone is refused");
	Tap::Equal(aForeign.Stop(), KErrNone, "a foreign stop is answered");
	Tap::Equal(aPlayer.Play(KDspTone), KErrAccessDenied, "a foreign stop does not end the tone");
	Tap::Equal(aPlayer.Stop(), KErrNone, "the owner stops the tone");
	Tap::Equal(aPlayer.WaitForEnd(), KErrNone, "the end of a stopped tone is reported");

	Tap::Equal(aPlayer.Play(KEndlessTone), KErrNone, "start the endless tone again");
	aPlayer.Close();
	Tap::Equal(aPlayer.Open(KSimbaToneChannel), KErrNone, "open the channel of the owner again");
}

GLDEF_C TInt E32Main() {
	RTonePlayer player;
	RTonePlayer foreign;
	TInt r = player.Open(KSimbaToneChannel);
	if (r == KErrNone)
		r = foreign.Open(KForeignChannel);
	Tap::Equal(r, KErrNone, "open the sessions");
	if (r != KErrNone)
		return Tap::Finish();

	TestBadTunes(player);
	TestOwner(player, foreign);
	TestDuration(player, KDspTone, KToneMs, "a dead owner frees the tone", "a tone of the DSP lasts one second");
	TestDuration(player, KSoftwareTone, KToneMs, "start a software tone", "a software tone lasts one second");
	TestDuration(player, KRepeatedNotes, KRepeatedMs, "start repeated notes", "the notes repeat three times");
	TestDuration(player, KKeys, KKeysMs, "start the tones of two keys", "the keys and the pause take their time");
	foreign.Close();
	player.Close();
	return Tap::Finish();
}
