#include <e32std.h>
#include "midi_channel.h"
#include "stopwatch.h"
#include "tap.h"

const TInt KSongSlots = 200;
const TInt KSongMs = 1000;
const TInt KDrainToleranceUs = 150000;
const TInt KFadeStartUs = 300000;
const TInt KFadeUs = 200000;
const TInt KStackSize = 0x2000;
const TUint8 KNoteOn = 0x90;
const TUint8 KNoteOff = 0x80;
const TUint8 KMeta = 0xFF;
const TUint8 KEndOfTrack = 0x2F;

static const TMidiEvent KSong[] = {
	{ 0, KNoteOn, 60, 1, 0 },
	{ 50, KNoteOff, 60, 0, 0 },
	{ 50, KNoteOn, 64, 1, 0 },
	{ 100, KNoteOff, 64, 0, 0 },
	{ 100, KNoteOn, 67, 1, 0 },
	{ 150, KNoteOff, 67, 0, 0 },
	{ KSongSlots, KMeta, KEndOfTrack, 0, 0 }
};

static const TMidiEvent KUnordered[] = {
	{ 10, KNoteOn, 60, 1, 0 },
	{ 5, KNoteOff, 60, 0, 0 },
	{ KSongSlots, KMeta, KEndOfTrack, 0, 0 }
};

static TPtrC8 Song() {
	return TPtrC8(reinterpret_cast<const TUint8*>(KSong), sizeof(KSong));
}

static TInt Play(RSiemensMidi& aMidi, const TDesC8& aSong) {
	TRequestStatus status;
	aMidi.Play(status, aSong);
	User::WaitForRequest(status);
	return status.Int();
}

static void TestDuration(RSiemensMidi& aMidi, TInt aExpectedMs, const char* aName) {
	TPtrC8 song(Song());
	TStopwatch stopwatch;
	TInt r = Play(aMidi, song);
	TInt elapsedUs = stopwatch.ElapsedUs();
	TInt expectedUs = aExpectedMs * 1000;
	Tap::InRange(r == KErrNone ? elapsedUs : r, expectedUs, expectedUs + KDrainToleranceUs, aName);
}

static void TestLiveControl(RSiemensMidi& aMidi) {
	const TMidiEvent note = { 0, KNoteOn, 72, 1, 0 };
	const TMidiEvent status = { 0, KMeta, 0, 0, 0 };
	Tap::Equal(aMidi.SendMessage(note), KErrNotReady, "no message without a song");
	Tap::Equal(aMidi.FadeOut(KFadeUs), KErrNotReady, "no fade without a song");

	TPtrC8 song(Song());
	TRequestStatus played;
	TStopwatch stopwatch;
	aMidi.Play(played, song);
	User::After(KFadeStartUs);
	Tap::Equal(aMidi.SendMessage(note), 1, "a message joins the first pass");
	Tap::Equal(aMidi.SendMessage(status), KErrArgument, "a message that is not a channel event is refused");
	Tap::Equal(aMidi.FadeOut(KFadeUs), KErrNone, "fade the song out");
	User::WaitForRequest(played);
	TInt elapsedUs = stopwatch.ElapsedUs();
	TInt expectedUs = KFadeStartUs + KFadeUs;
	Tap::InRange(played == KErrNone ? elapsedUs : played.Int(), expectedUs, expectedUs + KDrainToleranceUs,
		"the song ends after the fade");
}

static void TestBadRequests(RSiemensMidi& aMidi) {
	Tap::Equal(Play(aMidi, KNullDesC8), KErrArgument, "an empty song is refused");
	Tap::Equal(Play(aMidi, Song().Left(sizeof(TMidiEvent) + 1)), KErrArgument, "half an event is refused");
	TPtrC8 unordered(reinterpret_cast<const TUint8*>(KUnordered), sizeof(KUnordered));
	Tap::Equal(Play(aMidi, unordered), KErrArgument, "events in a wrong order stop the song");
	Tap::Equal(aMidi.SetVolume(16), KErrArgument, "a wrong volume is refused");
	Tap::Equal(aMidi.SetRate(KMidiMinRate - 1), KErrArgument, "a wrong rate is refused");
	Tap::Equal(aMidi.SetTempo(3), KErrArgument, "a wrong tempo is refused");
	Tap::Equal(aMidi.SetBalance(101), KErrArgument, "a wrong balance is refused");
	Tap::Equal(aMidi.SetPitch(KMidiMaxPitchCents + 1), KErrNotSupported, "a wrong pitch is refused");
}

static void TestOwner(RSiemensMidi& aMidi) {
	RSiemensMidi second;
	Tap::Equal(second.Open(), KErrNone, "open a second player");
	Tap::Equal(second.SetVolume(0), KErrNone, "the second player has no sound either");
	TPtrC8 song(Song());
	TRequestStatus status;
	aMidi.Play(status, song);
	Tap::Equal(Play(second, song), KErrInUse, "only one song plays");
	User::After(KSongMs * 1000 / 2);
	TInt position = aMidi.PositionSlots();
	Tap::InRange(position, KSongSlots / 4, KSongSlots * 3 / 4, "the position follows the song");
	Tap::Equal(second.PositionSlots(), 0, "the refused player has no position");
	aMidi.Stop();
	User::WaitForRequest(status);
	Tap::Equal(status.Int(), KErrCancel, "stop the song");
	Tap::Equal(Play(second, song), KErrNone, "the second player follows");
	second.Close();
}

static TInt HoldPlayer(TAny*) {
	RSiemensMidi midi;
	TInt r = midi.Open();
	TPtrC8 song(Song());
	TRequestStatus status;
	if (r == KErrNone) {
		midi.SetVolume(0);
		midi.Play(status, song);
	}
	RThread::Rendezvous(r);
	User::WaitForAnyRequest();
	return KErrNone;
}

static void TestDeadClient(RSiemensMidi& aMidi) {
	RThread thread;
	TInt r = thread.Create(_L("midi client"), HoldPlayer, KStackSize, NULL, NULL);
	Tap::Equal(r, KErrNone, "create another client");
	if (r != KErrNone)
		return;
	TRequestStatus ready;
	TRequestStatus dead;
	thread.Rendezvous(ready);
	thread.Logon(dead);
	thread.Resume();
	User::WaitForRequest(ready);
	Tap::Equal(Play(aMidi, Song()), KErrInUse, "the other client plays");
	thread.Kill(KErrNone);
	User::WaitForRequest(dead);
	thread.Close();
}

GLDEF_C TInt E32Main() {
	RSiemensMidi midi;
	TInt r = midi.Open();
	Tap::Equal(r, KErrNone, "open the player");
	if (r != KErrNone)
		return Tap::Finish();
	Tap::Equal(midi.SetVolume(0), KErrNone, "play without sound");

	TestDeadClient(midi);
	TestDuration(midi, KSongMs, "a dead client frees the player and the song lasts one second");
	TestBadRequests(midi);
	TestOwner(midi);
	Tap::Equal(midi.SetRate(2 * KMidiNormalRate), KErrNone, "set the double rate");
	TestDuration(midi, KSongMs / 2, "the double rate takes half the time");
	midi.SetRate(KMidiNormalRate);
	Tap::Equal(midi.SetTempo(2 * MidiBpm(KMidiDefaultUs)), KErrNone, "set the double tempo");
	TestDuration(midi, KSongMs / 2, "the double tempo takes half the time");
	midi.SetTempo(0);
	TestLiveControl(midi);
	Tap::Equal(midi.SetRepeats(2, 250000), KErrNone, "repeat the song after a pause");
	TestDuration(midi, 2 * KSongMs + 250, "the song plays twice with one pause");
	midi.Close();
	return Tap::Finish();
}
