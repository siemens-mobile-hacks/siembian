#include "pcm_observer.h"
#include "audio_player.h"
#include "../../../drivers/isi/test/isc.h"

static void CheckMediaL(RIscTest& aIsc, TInt aVolume, TInt aEnabled) {
	_LIT8(KRead, "\x00\x00\x6c\x0b\x06\x00\x00\x18\x01\x11\x04\x02");
	_LIT8(KValue, "\x00\x6c\x00\x0b\x0e\x00\x18\x00\x01\x12\x04\x01\x02\x08\x02\x00\x00\x00\x00\x00");
	TBuf8<12> request(KRead);
	TBuf8<20> value(KValue);
	value[17] = aVolume;
	User::LeaveIfError(aIsc.Exchange(request, value));
	request[10] = value[10] = 5;
	request[11] = value[14] = 8;
	value[17] = aEnabled;
	User::LeaveIfError(aIsc.Exchange(request, value));
}

static void CheckPlayerL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MediaClientAudio.dll")));
	CleanupClosePushL(dll);
	TNewPlayer create = reinterpret_cast<TNewPlayer>(dll.Lookup(19));
	if (!create)
		User::Leave(KErrNotSupported);

	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	TAudioObserver music = TAudioObserver();
	CAudioPlayer* track = create(_L("z:\\resource\\tone.mp3"), music, 0, 0, NULL);
	CleanupStack::PushL(track);
	RunFor(*timer, 5000000);
	if (!music.iInitialized)
		User::Leave(KErrTimedOut);
	User::LeaveIfError(music.iError);

	User::LeaveIfError(track->SetVolume(5));
	track->Play();
	RunFor(*timer, 1000000);
	if (music.iPlayed)
		User::Leave(KErrCorrupt);
	RDebug::Print(_L("Wired MP3 unplug"));
	RunFor(*timer, 5000000);
	RDebug::Print(_L("Wired MP3 interrupted %d"), music.iError);
	if (!music.iPlayed || music.iError != KErrDied)
		User::Leave(KErrCorrupt);

	music.iPlayed = EFalse;
	track->Play();
	RunFor(*timer, 5000000);
	if (!music.iPlayed)
		User::Leave(KErrTimedOut);
	User::LeaveIfError(music.iError);
	CleanupStack::PopAndDestroy(3);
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
	TCommand stop = reinterpret_cast<TCommand>(dll.Lookup(28));
	TObserver stream = TObserver();
	stream.iSubmit = reinterpret_cast<TCommand>(dll.Lookup(33));
	if (!create || !init || !configure || !play || !stop || !stream.iSubmit || !volume)
		User::Leave(KErrNotSupported);

	stream.iDevice = create();
	CleanupStack::PushL(stream.iDevice);
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	stream.iError = KErrTimedOut;
	init(stream.iDevice, stream, 1);
	RunFor(*timer, 3000000);
	User::LeaveIfError(stream.iError);
	RIscTest accessory;
	CleanupClosePushL(accessory);
	User::LeaveIfError(accessory.Open(24));
	_LIT8(KEvents, "\x1c\x2f\x1c\x32");
	_LIT8(KClick, "\x00\x6c\x00\x1c\x0e\x00\x18\x00\x00\x32\x00\x01\x01\x08\x00\x01\x00\x00\x00\x00");
	_LIT8(KState, "\x00\x00\x6c\x1c\x06\x00\x00\x18\x01\x2d\x00\x00");
	_LIT8(KHeadset, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x01\x2e\x01\x01\x00\x00\x00\x00");
	_LIT8(KRemoved, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x00\x2f\xff\xff\x00\x00\x00\x00");
	_LIT8(KInserted, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x00\x2f\x01\x01\x00\x00\x00\x00");
	User::LeaveIfError(accessory.Subscribe(KEvents));
	User::LeaveIfError(accessory.Exchange(KState, KHeadset));
	RLibrary base;
	User::LeaveIfError(base.Load(_L("EffectBase.dll")));
	CleanupClosePushL(base);
	typedef CBase* (*TInterface)(CBase*, TUid);
	TInterface get = reinterpret_cast<TInterface>(dll.Lookup(14));
	TCommand enable = reinterpret_cast<TCommand>(base.Lookup(3));
	TCommand disable = reinterpret_cast<TCommand>(base.Lookup(4));
	typedef TInt (*TGet)(CBase*);
	TGet enabled = reinterpret_cast<TGet>(base.Lookup(12));
	TGet rights = reinterpret_cast<TGet>(base.Lookup(11));
	RLibrary eq;
	User::LeaveIfError(eq.Load(_L("AudioEqualizerEffect.dll")));
	CleanupClosePushL(eq);
	typedef void (*TBand)(CBase*, TInt8, TInt);
	TBand band = reinterpret_cast<TBand>(eq.Lookup(5));
	if (!get || !enable || !disable || !enabled || !rights || !band)
		User::Leave(KErrNotSupported);

	TObserver peer = TObserver();
	peer.iDevice = create();
	CleanupStack::PushL(peer.iDevice);
	peer.iError = KErrTimedOut;
	init(peer.iDevice, peer, 1);
	RunFor(*timer, 3000000);
	User::LeaveIfError(peer.iError);
	TFormat stereo = { 32, 2, 2, 4096 };
	configure(stream.iDevice, stereo);
	configure(peer.iDevice, stereo);
	TUid uid = TUid::Uid(0x10203836);
	CBase* widening = get(stream.iDevice, uid);
	if (!widening)
		User::Leave(KErrNotSupported);
	CleanupStack::PushL(widening);
	CBase* observer = get(peer.iDevice, uid);
	if (!observer)
		User::Leave(KErrNotSupported);
	CleanupStack::PushL(observer);
	CBase* equalizer = get(stream.iDevice, TUid::Uid(0x1020382a));
	if (!equalizer)
		User::Leave(KErrNotSupported);
	CleanupStack::PushL(equalizer);
	for (TInt i = 0; i < 5; ++i) {
		if (i == 4) {
			RDebug::Print(_L("Wired press mono"));
			User::After(900000);
			RDebug::Print(_L("Wired release mono"));
			User::LeaveIfError(accessory.Receive(KClick));
			RDebug::Print(_L("Wired press again"));
			User::After(500000);
			RDebug::Print(_L("Wired unplug held"));
			User::LeaveIfError(accessory.Receive(KRemoved));
			CheckMediaL(accessory, 5, 0);
			RDebug::Print(_L("Wired insert held"));
			User::LeaveIfError(accessory.Receive(KInserted));
			RDebug::Print(_L("Wired charger on"));
			User::After(300000);
			RDebug::Print(_L("Wired release held"));
			User::After(300000);
			RDebug::Print(_L("Wired charger off"));
			User::After(300000);
			RDebug::Print(_L("Wired remove stereo"));
			User::LeaveIfError(accessory.Receive(KRemoved));
			RDebug::Print(_L("Wired cable"));
			User::LeaveIfError(accessory.Receive(KInserted));
			CheckMediaL(accessory, 0, 0);
			disable(widening);
		}
		stream.iRate = i == 0 || i == 3 ? 44100 : 48000;
		stream.iFrequency = 1000 + i * 200;
		stream.iRemaining = 3 * stream.iRate;
		stream.iError = KErrTimedOut;
		TFormat config = { stream.iRate == 44100 ? 32 : 64, 2, 2, 4096 };
		configure(stream.iDevice, config);
		volume(stream.iDevice, 5);
		if (i == 1) {
			band(equalizer, 3, 600);
			enable(equalizer);
			enable(widening);
		} else if (i == 2) {
			disable(equalizer);
		}
		play(stream.iDevice);
		if (i == 0)
			RDebug::Print(_L("Wired press stereo"));
		RunFor(*timer, 1000000);
		if (i == 0 && stream.iError == KErrTimedOut) {
			volume(stream.iDevice, 7);
			enable(widening);
			RunFor(*timer, 1000000);
			if (!enabled(observer) || rights(observer) || enabled(equalizer))
				User::Leave(KErrCorrupt);
			disable(widening);
		}
		RDebug::Print(_L("Wired playing %d"), i);
		if (stream.iError == KErrTimedOut)
			RunFor(*timer, 4000000);
		RDebug::Print(_L("Wired done %d %d"), i, stream.iError);
		if (enabled(observer) != (i > 0 && i < 4) || enabled(equalizer) != (i == 1))
			User::Leave(KErrCorrupt);
		stop(stream.iDevice);
		if (stream.iError != ((i == 1 || i == 4) ? KErrDisconnected : KErrUnderflow))
			User::Leave(KErrCorrupt);
		if (i == 0) {
			User::LeaveIfError(accessory.Receive(KClick));
		} else if (i == 1) {
			User::LeaveIfError(accessory.Receive(KRemoved));
			CheckMediaL(accessory, 0, 0);
		} else if (i == 2) {
			User::LeaveIfError(accessory.Receive(KInserted));
			CheckMediaL(accessory, 0, 0);
		}
		User::After(1000000);
	}
	User::LeaveIfError(accessory.Receive(KRemoved));
	CheckMediaL(accessory, 5, 0);
	CleanupStack::PopAndDestroy(3);

	TFormat mix = { 64, 2, 2, 4096 };
	peer.iSubmit = stream.iSubmit;
	TObserver* sources[] = { &stream, &peer };
	for (TInt i = 0; i < 2; ++i) {
		TObserver& source = *sources[i];
		configure(source.iDevice, mix);
		volume(source.iDevice, 5);
		source.iRate = 48000;
		source.iFrequency = i ? 900 : 500;
		source.iRemaining = 3 * source.iRate;
		source.iError = KErrTimedOut;
		play(source.iDevice);
		RunFor(*timer, 650000);
		if (source.iError != KErrTimedOut)
			User::Leave(KErrCorrupt);
	}
	RDebug::Print(_L("Wired reconnect"));
	RunFor(*timer, 3000000);
	if (stream.iError == KErrTimedOut || peer.iError == KErrTimedOut)
		RunFor(*timer, 3000000);
	RDebug::Print(_L("Wired interrupted %d %d"), stream.iError, peer.iError);
	if (stream.iError != KErrDisconnected || peer.iError != KErrDisconnected)
		User::Leave(KErrCorrupt);
	stop(peer.iDevice);
	stop(stream.iDevice);
	User::LeaveIfError(accessory.Receive(KInserted));
	CheckMediaL(accessory, 5, 1);
	CleanupStack::PopAndDestroy(7);
	CheckPlayerL();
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
	RDebug::Print(_L("Wired regression result %d"), r);
	return r;
}
