#include "pcm_observer.h"

class TEffectStream : public TObserver {
public:
	void BufferToBeFilled(TAny* aBuffer) {
		typedef TDes8& (*TData)(TAny*);
		TData data = (*reinterpret_cast<TData**>(aBuffer))[8];
		TDes8& buffer = data(aBuffer);
		TInt frames = Min(iRemaining, buffer.MaxLength() / 4);
		buffer.SetLength(frames * 4);
		TInt16* samples = reinterpret_cast<TInt16*>(const_cast<TUint8*>(buffer.Ptr()));
		for (TInt i = 0; i < frames; ++i) {
			TInt sample = 0;
			if (iRemaining > iRate)
				sample = Sine(iPhase[0], iRate) + Sine(iPhase[1], iRate);
			samples[2 * i] = samples[2 * i + 1] = sample * 2;
			iPhase[0] = (iPhase[0] + 100) % iRate;
			iPhase[1] = (iPhase[1] + 1100) % iRate;
			--iRemaining;
		}
		if (!iRemaining)
			static_cast<TInt*>(aBuffer)[9] = ETrue;
		iSubmit(iDevice);
	}
};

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
	TEffectStream stream = TEffectStream();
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
	RLibrary base;
	User::LeaveIfError(base.Load(_L("EffectBase.dll")));
	CleanupClosePushL(base);
	typedef CBase* (*TInterface)(CBase*, TUid);
	TInterface get = reinterpret_cast<TInterface>(dll.Lookup(14));
	TCommand enable = reinterpret_cast<TCommand>(base.Lookup(3));
	TCommand disable = reinterpret_cast<TCommand>(base.Lookup(4));
	if (!get || !enable || !disable)
		User::Leave(KErrNotSupported);
	TFormat config = { 64, 2, 2, 4096 };
	configure(stream.iDevice, config);
	volume(stream.iDevice, 7);
	stream.iRate = 48000;
	RLibrary room;
	User::LeaveIfError(room.Load(_L("EnvironmentalReverbEffect.dll")));
	CleanupClosePushL(room);
	typedef TInt (*TGet)(CBase*);
	TGet enabled = reinterpret_cast<TGet>(base.Lookup(12));
	TGet rights = reinterpret_cast<TGet>(base.Lookup(11));
	if (!enabled || !rights)
		User::Leave(KErrNotSupported);
	TObserver peer = TObserver();
	peer.iDevice = create();
	CleanupStack::PushL(peer.iDevice);
	peer.iError = KErrTimedOut;
	init(peer.iDevice, peer, 1);
	RunFor(*timer, 3000000);
	User::LeaveIfError(peer.iError);
	configure(peer.iDevice, config);
	const TInt ids[] = { 0, 0x10203827, 0x10203837 };
	for (TInt i = 0; i < 3; ++i) {
		CBase* effect = NULL;
		CBase* observer = NULL;
		const TInt levels[] = { -600, -300, -300, -100 };
		if (i) {
			effect = get(stream.iDevice, TUid::Uid(ids[i]));
			if (!effect)
				User::Leave(KErrNotSupported);
			CleanupStack::PushL(effect);
			observer = get(peer.iDevice, TUid::Uid(ids[i]));
			if (!observer)
				User::Leave(KErrNotSupported);
			CleanupStack::PushL(observer);
			if (i == 2) {
				const TInt setters[] = { 18, 10, 11, 6 };
				for (TInt k = 0; k < 4; ++k) {
					TSet set = reinterpret_cast<TSet>(room.Lookup(setters[k]));
					if (!set)
						User::Leave(KErrNotSupported);
					set(effect, levels[k]);
				}
			}
			enable(effect);
		}
		stream.iRemaining = (i ? 3 : 6) * stream.iRate;
		stream.iError = KErrTimedOut;
		play(stream.iDevice);
		RunFor(*timer, 9000000);
		stop(stream.iDevice);
		RDebug::Print(_L("Effect %d done %d"), i, stream.iError);
		if (stream.iError != KErrUnderflow)
			User::Leave(KErrCorrupt);
		if (effect) {
			if (!enabled(observer) || rights(observer))
				User::Leave(KErrCorrupt);
			if (i == 2) {
				const TInt getters[] = { 39, 34, 35, 45 };
				for (TInt k = 0; k < 4; ++k) {
					TGet getLevel = reinterpret_cast<TGet>(room.Lookup(getters[k]));
					if (!getLevel || getLevel(observer) != levels[k])
						User::Leave(KErrCorrupt);
				}
			}
			disable(effect);
			RunFor(*timer, 200000);
			if (enabled(observer))
				User::Leave(KErrCorrupt);
			CleanupStack::PopAndDestroy(observer);
			CleanupStack::PopAndDestroy(effect);
		}
		User::After(500000);
	}
	CleanupStack::PopAndDestroy(6);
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
	RDebug::Print(_L("Effects regression result %d"), r);
	return r;
}
