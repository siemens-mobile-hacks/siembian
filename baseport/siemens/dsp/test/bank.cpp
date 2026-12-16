#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "../midi.h"
#include "bank_data.h"

static TDynamicDfcQue* TheQueue;
static TDfc* TheReady;
static TInt TheFrame;
static TUint32 TheStart;
static TUint16 ThePacket[KDspMidiFrameWords];

static TMidiSynth TheSynth;

static TInt CheckSlots() {
	TheSynth.Reset();
	TheSynth.StartSlot(ThePacket);
	TheSynth.Event(0xb0, 7, 127);
	if (TheSynth.Event(0x90, 69, 127) != KErrNone)
		return 5;
	static const TUint16 KNote[] = {
		0x0d00, 0x5f11, 0x9111, 0x0101, 0xb280, 0x6552, 0xa5c5, 0xf0f2, 64,
		0x9800, 0x9110, 0x0011, 0x0077
	};
	for (TInt i = 0; i < 13; ++i) {
		if (ThePacket[i] != KNote[i])
			return 6;
	}
	for (TInt i = 1; i < 4; ++i) {
		if (TheSynth.Event(0x90, 69 + i, 127) != KErrNone)
			return 7;
	}
	if (TheSynth.Event(0x90, 73, 127) != KErrOverflow || ThePacket[9] != 0x1800 || ThePacket[48] != 0x9803)
		return 8;
	TheSynth.StartSlot(ThePacket + 64);
	if (TheSynth.Event(0x90, 73, 127) != KErrNone || ThePacket[73] != 0x9804)
		return 9;
	TheSynth.Event(0xb0, 64, 127);
	TheSynth.StartSlot(ThePacket);
	TheSynth.Event(0x90, 69, 0);
	if (ThePacket[0] != 0xb800)
		return 10;
	TheSynth.Event(0xb0, 64, 0);
	if (ThePacket[0] != 0x8000)
		return 11;
	TheSynth.StartSlot(ThePacket);
	for (TInt i = 0; i < 8; ++i) {
		if (TheSynth.Event(0xb0, 10, i) != KErrNone)
			return 12;
	}
	if (ThePacket[62] != 0xa804 || ThePacket[63] != 0x0278)
		return 13;
	if (TheSynth.Event(0xb0, 7, 127) != KErrOverflow)
		return 14;
	TheSynth.StartSlot(ThePacket + 64);
	if (TheSynth.Event(0xb0, 7, 127) != KErrNone || ThePacket[70] != 0x9004 || ThePacket[71] != 0x5f01)
		return 15;
	TMidiSynth::ReleaseFrame(ThePacket);
	if (ThePacket[0] != 0x2000 || ThePacket[1] != 0x2001 || ThePacket[63] != 0xa03f ||
		ThePacket[64] != 0 || ThePacket[127] != 0x803f || ThePacket[128] != 0xb800 || ThePacket[192] != 0xb800)
		return 16;
	TheSynth.Reset();
	for (TInt i = 0; i < 33; ++i) {
		if (!(i % 4))
			TheSynth.StartSlot(ThePacket);
		if (TheSynth.Event(0x90, 60, 110) != KErrNone)
			return 17;
	}
	TheSynth.StartSlot(ThePacket, 15, 50);
	if (ThePacket[0] != 0x2800 || ThePacket[62] != 0xa81f || ThePacket[63] != 0x0220)
		return 22;
	TheSynth.StartSlot(ThePacket, 15, 50);
	if (ThePacket[0] != 0xa820 || ThePacket[1] != 0x0220)
		return 23;
	for (TInt i = 0; i < 3; ++i) {
		TheSynth.StartSlot(ThePacket, 15, 50, 1200);
		if (ThePacket[0] != ((i == 2 ? 0x9800 : 0x1800) | (i * 16)) || ThePacket[1] != 0x5654)
			return 24;
	}
	TheSynth.StartSlot(ThePacket, 15, 50, 1200);
	if (TheSynth.EndPass() || ThePacket[0] != 0x2000 || ThePacket[63] != 0x801f)
		return 18;
	TheSynth.StartSlot(ThePacket, 15, 50, 1200);
	if (!TheSynth.EndPass() || ThePacket[0] != 0x2020 || ThePacket[1] != 0x8020)
		return 19;
	TheSynth.Event(0xb0, 7, 127);
	if (TheSynth.Event(0x90, 69, 127) != KErrNone || ThePacket[1] != 0x0020)
		return 20;
	for (TInt i = 0; i < 13; ++i) {
		TUint16 expected = i == 8 ? 32 : KNote[i];
		if (i == 2 || i == 10)
			expected += 4;
		if (ThePacket[2 + i] != expected)
			return 21;
	}
	TheSynth.StartSlot(ThePacket, 0, 50, 1200);
	if (ThePacket[0] != 0x1000 || ThePacket[1] != 0x4001 || ThePacket[62] != 0x901f || ThePacket[63] != 0x4001)
		return 29;
	TheSynth.StartSlot(ThePacket, 0, 50, 1200);
	if (ThePacket[0] != 0x9020 || ThePacket[1] != 0x4001)
		return 30;
	TheSynth.StartSlot(ThePacket, 15, 50, 1200);
	if (ThePacket[0] != 0x9000 || ThePacket[1] != 0x5f01)
		return 31;
	TheSynth.StartSlot(ThePacket, 15, 50, 1200);
	if (TheSynth.Event(0x80, 69, 0) != KErrNone || ThePacket[0] != 0x8000)
		return 25;
	struct TClock {
		TInt iRateHz;
		TUint16 iA4;
		TUint16 iSnare;
	};
	static const TClock KClocks[] = {
		{ 32000, 0x9110, 0x60d0 },
		{ 44100, 0x6950, 0x4650 },
		{ 48000, 0x60d0, 0x4090 }
	};
	for (TInt i = 0; i < 3; ++i) {
		const TClock& clock = KClocks[i];
		TheSynth.Reset(clock.iRateHz);
		TheSynth.StartSlot(ThePacket);
		if (TheSynth.Event(0x90, 69, 127) != KErrNone || ThePacket[2] != (clock.iA4 | 1) || ThePacket[10] != clock.iA4)
			return 28;
		if (TheSynth.Event(0x99, 38, 127) != KErrNone || ThePacket[15] != clock.iSnare)
			return 26;
		TheSynth.Reset(clock.iRateHz);
		TheSynth.StartSlot(ThePacket, 15, 0, -1200);
		if (TheSynth.Event(0x99, 38, 127) != KErrNone || ThePacket[2] != clock.iSnare)
			return 27;
	}
	return KErrNone;
}

static TInt EncodeFrame() {
	for (TInt i = 64; i < KDspMidiFrameWords; i += 64)
		ThePacket[i] = 0xb800;
	TheSynth.StartSlot(ThePacket, 15, 0, TheFrame >= 120 ? -50 : 0);
	if (TheFrame >= 85 && TheFrame < 90) {
		TMidiSynth::ReleaseFrame(ThePacket);
		return KErrNone;
	}
	switch (TheFrame) {
		case 0:
			TheSynth.Event(0xb0, 7, 127);
			return TheSynth.Event(0x90, 69, 127);
		case 15:
			return TheSynth.Event(0xe0, 127, 127);
		case 25:
			TheSynth.Event(0xb0, 64, 127);
			return TheSynth.Event(0x80, 69, 0);
		case 30:
			return TheSynth.Event(0xb0, 64, 0);
		case 45:
			return TheSynth.Event(0x99, 38, 127);
		case 60:
			TheSynth.Event(0xc1, 40, 0);
			TheSynth.Event(0x91, 60, 110);
			return TheSynth.Event(0x91, 67, 110);
		case 110:
			TheSynth.Reset();
			return TheSynth.Event(0x90, 69, 127);
	}
	return KErrNone;
}

static void Send(TAny* /*aPtr*/) {
	if (TheFrame == 130) {
		TInt ticks = NKern::TickCount() - TheStart;
		Kern::Printf("MIDI 130 frames in %d ticks", ticks);
		TInt r = Pmb8876Dsp::ClosePlayback();
		if (r == KErrNone)
			r = CheckBank();
		if (ticks + 1 < NKern::TimerTicks(2500) || ticks > NKern::TimerTicks(2650))
			r = KErrTimedOut;
		Kern::Printf("MIDI playback regression result %d", r);
		return;
	}
	TInt r = EncodeFrame();
	++TheFrame;
	if (r == KErrNone)
		r = Pmb8876Dsp::WriteMidi(ThePacket, TheReady);
	if (r != KErrNone)
		Kern::Printf("MIDI playback regression result %d", r);
}

static void Opened(TInt aResult) {
	if (aResult != KErrNone) {
		Kern::Printf("MIDI open regression result %d", aResult);
		return;
	}
	if (!Pmb8876Dsp::IsMidiChannel(0) || Pmb8876Dsp::PlaybackReady(0) ||
		Pmb8876Dsp::WritePlayback(0, NULL, 0) != KErrNotReady ||
		Pmb8876Dsp::SetPlaybackGain(0, 0) != KErrNotSupported ||
		Pmb8876Dsp::LoadMidiBank(TheQueue, Opened) != KErrInUse) {
		Pmb8876Dsp::ClosePlayback();
		Kern::Printf("MIDI playback regression result 5");
		return;
	}
	TheStart = NKern::TickCount();
	TheReady->SetFunction(Send);
	TheSynth.Reset();
	Send(NULL);
}

static void Complete(TInt aResult) {
	if (aResult == KErrNone)
		aResult = CheckBank();
	if (aResult == KErrNone)
		aResult = Pmb8876Dsp::LoadMidiBank(TheQueue, Complete);
	if (aResult != KErrNone) {
		Kern::Printf("MIDI bank regression result %d", aResult);
		return;
	}
	Kern::Printf("MIDI verified bank in %u ticks", NKern::TickCount() - TheStart);
	aResult = CheckSlots();
	if (aResult == KErrNone)
		aResult = Pmb8876Dsp::SetPlaybackVolume(10, 0);
	if (aResult == KErrNone)
		aResult = Pmb8876Dsp::OpenMidi(Opened);
	if (aResult != KRequestPending)
		Opened(aResult);
}

static void Start(TAny* /*aSelf*/) {
	TheStart = NKern::TickCount();
	TInt r = Pmb8876Dsp::LoadMidiBank(TheQueue, Complete);
	if (r != KRequestPending)
		Kern::Printf("MIDI bank regression result %d", r ? r : 4);
}

DECLARE_STANDARD_EXTENSION() {
	_LIT(KName, "MidiTest");
	TInt r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	TheReady = new TDfc(Start, NULL, TheQueue, 1);
	if (!TheReady)
		return KErrNoMemory;
	TheReady->Enque();
	return KErrNone;
}
