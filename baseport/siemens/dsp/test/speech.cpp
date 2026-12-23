#include "pcm_observer.h"
#include "../midi_channel.h"
#include "../../../drivers/isi/test/isc.h"
#include "../../../drivers/isi/test/speech_route.h"

static TInt CommandL(RIscTest& aRoute, TSpeechCommand aCommand) {
	_LIT8(KRequest, "\x00\x00\x6c\xe7\x06\x00\x00\x18\x01\x00\x00\x00");
	TBuf8<12> request(KRequest);
	request[9] = aCommand;
	User::LeaveIfError(aRoute.Send(request));
	TBuf8<14> response;
	User::LeaveIfError(aRoute.ReceiveFrame(response));
	if (response.Length() != 14 || response[3] != 0xe7 || response[9] != 4)
		User::Leave(KErrCorrupt);
	TPckgBuf<TInt> result;
	result.Copy(response.Mid(10));
	return result();
}

static void CheckPreemptionL(RIscTest& aRoute) {
	RIscTest tone;
	CleanupClosePushL(tone);
	User::LeaveIfError(tone.Open(26));
	_LIT8(KDigit, "\x00\x00\x6c\x77\x32\x00\x00\x1a\x00\x01\x00\x02\x00\x00\x00\x14"
		"\x06\x06\x00\x00\x00\xff\x00\x00\x00\x80\x00\x03\xfe\x00\x00\x00"
		"\x01\x00\x00\x14\x00\x0c\x01\x00\x11\x01\x0f\x04\x31\xc8\x04\x00\x64\x10\x0b\x00\x00\x00\x00\x00");
	_LIT8(KPlaying, "\x00\x6c\x00\x77\x06\x00\x1a\x00\x00\x02\x00\x00");
	_LIT8(KEnded, "\x00\x6c\x00\x77\x06\x00\x1a\x00\x00\x09\x00\x00");
	User::LeaveIfError(tone.Exchange(KDigit, KPlaying));
	User::LeaveIfError(CommandL(aRoute, ESpeechStart));
	User::LeaveIfError(tone.Receive(KEnded));
	User::LeaveIfError(CommandL(aRoute, ESpeechStop));
	CleanupStack::PopAndDestroy(&tone);

	RSiemensMidi midi;
	CleanupClosePushL(midi);
	User::LeaveIfError(midi.Open());
	const TMidiEvent notes[] = {
		{ 0, 0x90, 72, 110, 0 },
		{ 800, 0xff, 0x2f, 0, 0 }
	};
	TPtrC8 song(reinterpret_cast<const TUint8*>(notes), sizeof(notes));
	TRequestStatus play;
	midi.Play(play, song);
	User::After(500000);
	if (play != KRequestPending || midi.PositionSlots() <= 0)
		User::Leave(KErrCorrupt);
	TInt speech = CommandL(aRoute, ESpeechStart);
	User::WaitForRequest(play);
	RDebug::Print(_L("Speech over MIDI %d player %d"), speech, play.Int());
	User::LeaveIfError(speech);
	if (play != KErrInUse)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(CommandL(aRoute, ESpeechStop));
	CleanupStack::PopAndDestroy(&midi);
	RDebug::Print(_L("Speech preempted tone and MIDI"));
}

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFDevSound.dll")));
	CleanupClosePushL(dll);
	typedef CBase* (*TNew)();
	typedef void (*TInit)(CBase*, TObserver&, TInt);
	typedef void (*TConfigure)(CBase*, const TFormat&);
	typedef void (*TSet)(CBase*, TInt);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(27));
	TInit init = reinterpret_cast<TInit>(dll.Lookup(6));
	TConfigure configure = reinterpret_cast<TConfigure>(dll.Lookup(3));
	TSet volume = reinterpret_cast<TSet>(dll.Lookup(37));
	TCommand play = reinterpret_cast<TCommand>(dll.Lookup(35));
	TCommand pause = reinterpret_cast<TCommand>(dll.Lookup(29));
	TCommand stop = reinterpret_cast<TCommand>(dll.Lookup(28));
	TObserver stream = TObserver();
	stream.iSubmit = reinterpret_cast<TCommand>(dll.Lookup(33));
	if (!create || !init || !configure || !play || !pause || !stop || !stream.iSubmit || !volume)
		User::Leave(KErrNotSupported);

	stream.iDevice = create();
	CleanupStack::PushL(stream.iDevice);
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	stream.iError = KErrTimedOut;
	init(stream.iDevice, stream, 1);
	RunFor(*timer, 3000000);
	User::LeaveIfError(stream.iError);
	RIscTest route;
	CleanupClosePushL(route);
	User::LeaveIfError(route.Open(24));
	CheckPreemptionL(route);
	TFormat config = { 64, 2, 2, 4096 };
	configure(stream.iDevice, config);
	volume(stream.iDevice, 7);
	stream.iRate = 48000;
	stream.iFrequency = 700;
	stream.iRemaining = 6 * stream.iRate;
	stream.iError = KErrTimedOut;
	play(stream.iDevice);
	RunFor(*timer, 1500000);
	if (stream.iError != KErrTimedOut || stream.iRemaining >= 5 * stream.iRate)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(CommandL(route, ESpeechStart));
	RunFor(*timer, 2000000);
	RDebug::Print(_L("Speech preempted media %d"), stream.iError);
	if (stream.iError != KErrInUse)
		User::Leave(KErrCorrupt);
	stop(stream.iDevice);
	_LIT8(KEvents, "\x1c\x2f");
	_LIT8(KInserted, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x00\x2f\x01\x01\x00\x00\x00\x00");
	_LIT8(KRemoved, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x00\x2f\xff\xff\x00\x00\x00\x00");
	User::LeaveIfError(route.Subscribe(KEvents));
	for (TInt i = 0; i < 2; ++i) {
		RDebug::Print(_L("Speech insert %d"), i);
		User::LeaveIfError(route.Receive(KInserted));
		if (CommandL(route, ESpeechTryCapture) != KErrInUse)
			User::Leave(KErrCorrupt);
		User::LeaveIfError(CommandL(route, i ? ESpeechStereo : ESpeechMono));
		RDebug::Print(_L("Mic started speech %d"), i);
		for (TInt block = 0; block < 5; ++block) {
			User::After(170000);
			TInt result = CommandL(route, ESpeechRead);
			if (block >= 2 || result != KErrCorrupt)
				User::LeaveIfError(result);
		}
		RDebug::Print(_L("Speech remove %d"), i);
		User::LeaveIfError(route.Receive(KRemoved));
		if (CommandL(route, ESpeechTryCapture) != KErrInUse)
			User::Leave(KErrCorrupt);
	}
	stream.iError = KErrTimedOut;
	play(stream.iDevice);
	RunFor(*timer, 2000000);
	stop(stream.iDevice);
	RDebug::Print(_L("Media during speech %d"), stream.iError);
	if (stream.iError != KErrInUse)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(CommandL(route, ESpeechStop));
	stream.iError = KErrTimedOut;
	stream.iFrequency = 1300;
	stream.iRemaining = 2 * stream.iRate;
	play(stream.iDevice);
	RunFor(*timer, 5000000);
	stop(stream.iDevice);
	if (stream.iError != KErrUnderflow || stream.iRemaining)
		User::Leave(KErrCorrupt);

	volume(stream.iDevice, 0);
	stream.iError = KErrTimedOut;
	stream.iRemaining = 3 * stream.iRate;
	play(stream.iDevice);
	RunFor(*timer, 600000);
	if (stream.iError != KErrTimedOut || stream.iRemaining == 3 * stream.iRate)
		User::Leave(KErrCorrupt);
	pause(stream.iDevice);
	User::LeaveIfError(CommandL(route, ESpeechStart));
	RunFor(*timer, 2000000);
	if (stream.iError != KErrInUse)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(CommandL(route, ESpeechStop));
	stream.iError = KErrTimedOut;
	stream.iRemaining = stream.iRate / 2;
	play(stream.iDevice);
	RunFor(*timer, 3000000);
	stop(stream.iDevice);
	if (stream.iError != KErrUnderflow || stream.iRemaining)
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(4);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	TRAPD(r, CheckL());
	CActiveScheduler::Install(NULL);
	delete cleanup;
	RDebug::Print(_L("Speech regression result %d"), r);
	return r;
}
