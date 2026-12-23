#include "pcm_observer.h"
#include "../../../drivers/isi/test/isc.h"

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
	_LIT8(KEvents, "\x1c\x2f");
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
	for (TInt i = 0; i < 4; ++i) {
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
		if (enabled(observer) != (i != 0) || enabled(equalizer) != (i == 1))
			User::Leave(KErrCorrupt);
		stop(stream.iDevice);
		if (stream.iError != (i == 1 ? KErrDisconnected : KErrUnderflow))
			User::Leave(KErrCorrupt);
		if (i == 1) {
			User::LeaveIfError(accessory.Receive(KRemoved));
		} else if (i == 2) {
			User::LeaveIfError(accessory.Receive(KInserted));
		}
		User::After(1000000);
	}
	CleanupStack::PopAndDestroy(10);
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
