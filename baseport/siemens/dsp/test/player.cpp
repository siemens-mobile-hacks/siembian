#include <e32debug.h>
#include "../midi_file.h"
#include "../../../drivers/isi/test/isc.h"

static TInt CheckChunks(RArray<TMidiEvent>& aEvents) {
	TUint8 file[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 8,
		0, 0x90, 69, 110, 80, 0xff, 0x2f, 0,
		'M', 'T', 'r', 'k', 0, 0, 0, 4,
		20, 0xff, 0x2f, 0
	};
	TPtrC8 data(file, sizeof(file));
	if (ParseMidiFile(data, aEvents) != KErrCorrupt)
		return 19;
	file[21] = 9;
	if (ParseMidiFile(data.Left(31), aEvents) != KErrCorrupt || aEvents.Count())
		return 15;
	file[21] = 8;
	file[14] = 'X';
	if (ParseMidiFile(data, aEvents) != KErrNone || aEvents.Count() != 1 || aEvents[0].iSlot != 20)
		return 16;
	file[21] = 64;
	if (ParseMidiFile(data, aEvents) != KErrCorrupt)
		return 17;
	static const TUint8 KLostStatus[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 15,
		0, 0x90, 69, 110, 0, 0xff, 1, 0, 80, 69, 0, 0, 0xff, 0x2f, 0
	};
	if (ParseMidiFile(TPtrC8(KLostStatus, sizeof(KLostStatus)), aEvents) != KErrCorrupt)
		return 18;
	return KErrNone;
}

static TInt Check(RIscTest& aAudio, RSiemensMidi& aPlayer, RSiemensMidi& aOther, RArray<TMidiEvent>& aEvents) {
	TInt r = aAudio.Open(37);
	if (r != KErrNone)
		return r;
	_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
	_LIT8(KOpened, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x01\x01\x00");
	_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	_LIT8(KSpeaker, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	if (aAudio.Exchange(KOpen, KOpened) != KErrNone || aAudio.Exchange(KSpeaker, KWritten) != KErrNone ||
		aAudio.Exchange(KEnable, KWritten) != KErrNone)
		return 1;
	r = aPlayer.Open();
	if (r != KErrNone)
		return r;
	r = aOther.Open();
	if (r != KErrNone)
		return r;
	TUint8 frames[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 1,
		'M', 'T', 'r', 'k', 0, 0, 0, 13,
		0, 0xff, 0x51, 3, 0x03, 0xd0, 0x90, 0x81, 0xea, 0x30, 0xff, 0x2f, 0
	};
	TPtrC8 timed(frames, sizeof(frames));
	TBool fixed = EFalse;
	const TUint8 rates[] = { 24, 25, 29, 30 };
	const TUint32 slots[] = { 250000, 240000, 200200, 200000 };
	for (TInt i = 0; i < 4; ++i) {
		frames[12] = 256 - rates[i];
		if (ParseMidiFile(timed, aEvents, &fixed) != KErrNone || !fixed ||
			aEvents.Count() != 1 || aEvents[0].iSlot != slots[i])
			return 10;
	}
	frames[12] = 256 - 26;
	if (ParseMidiFile(timed, aEvents) != KErrCorrupt)
		return 11;
	frames[12] = 256 - 25;
	frames[13] = 0;
	if (ParseMidiFile(timed, aEvents) != KErrCorrupt)
		return 12;
	static const TUint8 KPatterns[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 2, 0, 2, 0, 120,
		'M', 'T', 'r', 'k', 0, 0, 0, 11,
		0, 0xff, 0x51, 3, 0x03, 0xd0, 0x90, 1, 0xff, 0x2f, 0,
		'M', 'T', 'r', 'k', 0, 0, 0, 8,
		1, 0x90, 72, 110, 120, 0xff, 0x2f, 0
	};
	if (ParseMidiFile(TPtrC8(KPatterns, sizeof(KPatterns)), aEvents) != KErrNone || aEvents.Count() != 4 ||
		aEvents[0].QuarterUs() != 250000 || !aEvents[1].IsPattern() || aEvents[2].iSlot != 1 || aEvents[3].iSlot != 101)
		return 13;
	static const TUint8 KSong[] = {
		'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1, 0, 2, 0, 100,
		'M', 'T', 'r', 'k', 0, 0, 0, 11,
		80, 0xff, 0x51, 3, 0x03, 0xd0, 0x90, 0, 0xff, 0x2f, 0,
		'M', 'T', 'r', 'k', 0, 0, 0, 18,
		0, 0x90, 69, 110, 80, 69, 0, 0, 72, 110, 0x81, 0x20, 72, 0, 0, 0xff, 0x2f, 0
	};
	TPtrC8 file(KSong, sizeof(KSong));
	if (ParseMidiFile(file.Left(file.Length() - 1), aEvents) != KErrCorrupt)
		return 5;
	r = ParseMidiFile(file, aEvents, &fixed);
	if (r != KErrNone)
		return r;
	if (fixed || aEvents.Count() != 6 || aEvents[1].iSlot != 80 || aEvents[1].iStatus != KMidiTempoEvent ||
		aEvents[1].QuarterUs() != 250000 || aEvents[2].iSlot != 80 || aEvents[3].iSlot != 80 ||
		aEvents[4].iSlot != 160 || aEvents[4].iStatus != 0x90 || aEvents[4].iSecond)
		return 6;
	for (TInt i = 0; i < 32; ++i) {
		TMidiEvent event = { 0, 0xc1, TUint8(i), 0, 0 };
		r = aEvents.Insert(event, 0);
		if (r != KErrNone)
			return r;
	}
	TPtrC8 song(reinterpret_cast<const TUint8*>(&aEvents[0]), aEvents.Count() * sizeof(TMidiEvent));
	TRequestStatus play;
	TRequestStatus busy;
	aPlayer.Play(play, song);
	aOther.Play(busy, song);
	User::WaitForRequest(busy);
	if (busy != KErrInUse) {
		aPlayer.Stop();
		User::WaitForRequest(play);
		return 2;
	}
	aPlayer.Stop();
	User::WaitForRequest(play);
	if (play != KErrCancel)
		return 3;
	aEvents[32].iFirst = 128;
	aOther.Play(play, song);
	User::WaitForRequest(play);
	if (play != KErrArgument) {
		RDebug::Print(_L("MIDI request after first cancel returned %d"), play.Int());
		return 7;
	}
	const TMidiEvent invalidTempo[] = {
		{ 0, KMidiTempoEvent, 9, 0x27, 0xc0 },
		{ 0, KMidiTempoEvent, 0, 0, 0 }
	};
	TPtrC8 malformed(reinterpret_cast<const TUint8*>(invalidTempo), sizeof(invalidTempo));
	aOther.Play(play, malformed);
	User::WaitForRequest(play);
	if (play != KErrArgument || aOther.Tempo(EFalse) != 100)
		return 14;
	aEvents[32].iFirst = 69;
	aOther.Play(play, song);
	User::After(300000);
	if (aPlayer.SetVolume(0) != KErrNone || aPlayer.PositionSlots() || aOther.PositionSlots() <= 0) {
		aOther.Stop();
		User::WaitForRequest(play);
		return 8;
	}
	User::WaitForRequest(play);
	if (play != KErrNone)
		return play.Int();
	aOther.Play(play, song);
	User::After(300000);
	aOther.Close();
	User::WaitForRequest(play);
	if (play != KErrCancel)
		return 4;
	const TMidiEvent restart[] = {
		{ 100, 0x90, 72, 110, 0 },
		{ 220, 0xff, 0x2f, 0, 0 }
	};
	TPtrC8 delayed(reinterpret_cast<const TUint8*>(restart), sizeof(restart));
	r = aPlayer.SetVolume(8);
	if (r != KErrNone)
		return r;
	aPlayer.Play(play, delayed);
	User::WaitForRequest(play);
	if (play != KErrNone)
		return play.Int();

	_LIT8(KEvents, "\x1c\x2f");
	_LIT8(KInserted, "\x00\x6c\x00\x1c\x0a\x00\x25\x00\x00\x2f\x01\x01\x00\x00\x00\x00");
	_LIT8(KRemoved, "\x00\x6c\x00\x1c\x0a\x00\x25\x00\x00\x2f\xff\xff\x00\x00\x00\x00");
	if (aAudio.Subscribe(KEvents) != KErrNone)
		return 30;
	const TMidiEvent held[] = {
		{ 0, 0x90, 72, 110, 0 },
		{ 800, 0xff, 0x2f, 0, 0 }
	};
	TPtrC8 sustained(reinterpret_cast<const TUint8*>(held), sizeof(held));
	aPlayer.Play(play, sustained);
	User::After(500000);
	if (play != KRequestPending || aPlayer.PositionSlots() <= 0)
		return 31;
	RDebug::Print(_L("MIDI insert"));
	User::WaitForRequest(play);
	if (play != KErrDisconnected || aAudio.Receive(KInserted) != KErrNone)
		return 32;
	_LIT8(KDigit, "\x00\x00\x6c\x77\x32\x00\x00\x25\x00\x01\x00\x02\x00\x00\x00\x14"
		"\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
		"\x01\x00\x00\x14\x00\x0c\x01\x00\x11\x01\x0f\x04\x31\x00\x04\x00\x64\x10\x0b\x00\x00\x00\x00\x00");
	_LIT8(KPlaying, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x02\x00\x00");
	_LIT8(KEnded, "\x00\x6c\x00\x77\x06\x00\x25\x00\x00\x09\x00\x00");
	if (aAudio.Exchange(KEnable, KWritten) != KErrNone || aAudio.Exchange(KDigit, KPlaying) != KErrNone)
		return 34;
	RDebug::Print(_L("Tone unplug"));
	if (aAudio.Receive(KEnded) != KErrNone || aAudio.Receive(KRemoved) != KErrNone)
		return 33;

	const TMidiEvent tail[] = {
		{ 0, 0x90, 72, 110, 0 },
		{ 80, 0xff, 0x2f, 0, 0 }
	};
	TPtrC8 fromSeek(reinterpret_cast<const TUint8*>(tail), sizeof(tail));
	TMidiStart start = { &song, 80 };
	r = aPlayer.SetRepeats(2, 0);
	if (r != KErrNone)
		return r;
	aPlayer.Play(play, fromSeek, &start);
	User::After(300000);
	TInt first = aPlayer.PositionSlots();
	User::After(350000);
	TInt second = aPlayer.PositionSlots();
	User::WaitForRequest(play);
	RDebug::Print(_L("MIDI seek and repeat positions %d and %d"), first, second);
	if (play != KErrNone)
		return play.Int();
	if (first <= 80 || first >= 160 || second <= 0 || second >= 80)
		return 9;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RIscTest audio;
	RSiemensMidi player;
	RSiemensMidi other;
	RArray<TMidiEvent> events;
	TInt r = CheckChunks(events);
	if (r == KErrNone)
		r = Check(audio, player, other, events);
	other.Close();
	player.Close();
	audio.Close();
	events.Close();
	RDebug::Print(_L("MIDI client regression result %d"), r);
	return r;
}
