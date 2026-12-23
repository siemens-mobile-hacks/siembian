#include "pcm_observer.h"

static void CheckL(TInt aWriter, TInt aInterface, TInt aPlay) {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFDevSound.dll")));
	CleanupClosePushL(dll);
	RLibrary effect;
	User::LeaveIfError(effect.Load(_L("AudioEqualizerEffect.dll")));
	CleanupClosePushL(effect);
	RLibrary base;
	User::LeaveIfError(base.Load(_L("EffectBase.dll")));
	CleanupClosePushL(base);

	typedef CBase* (*TNew)();
	typedef void (*TInit)(CBase*, TObserver&, TInt);
	typedef void (*TConfigure)(CBase*, const TFormat&);
	typedef void (*TSet)(CBase*, TInt);
	typedef TInt (*TGet)(CBase*);
	typedef CBase* (*TInterface)(CBase*, TUid);
	typedef void (*TBand)(CBase*, TInt8, TInt);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(27));
	TInit init = reinterpret_cast<TInit>(dll.Lookup(6));
	TConfigure configure = reinterpret_cast<TConfigure>(dll.Lookup(3));
	TCommand play = reinterpret_cast<TCommand>(dll.Lookup(35));
	TCommand stop = reinterpret_cast<TCommand>(dll.Lookup(28));
	TCommand submit = reinterpret_cast<TCommand>(dll.Lookup(33));
	TSet volume = reinterpret_cast<TSet>(dll.Lookup(37));
	TGet maximum = reinterpret_cast<TGet>(dll.Lookup(34));
	TInterface get = reinterpret_cast<TInterface>(dll.Lookup(14));
	TBand band = reinterpret_cast<TBand>(effect.Lookup(5));
	TCommand enable = reinterpret_cast<TCommand>(base.Lookup(3));
	TCommand disable = reinterpret_cast<TCommand>(base.Lookup(4));
	if (!create || !init || !configure || !play || !stop || !submit || !volume || !maximum || !get ||
			!band || !enable || !disable)
		User::Leave(KErrNotSupported);

	TObserver streams[2] = {};
	CBase* eq[2];
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	for (TInt i = 0; i < 2; ++i) {
		TObserver& stream = streams[i];
		stream.iDevice = create();
		CleanupStack::PushL(stream.iDevice);
		stream.iError = KErrTimedOut;
		init(stream.iDevice, stream, 1);
		RunFor(*timer, 5000000);
		User::LeaveIfError(stream.iError);
		TFormat config = { 64, 2, 2, 4096 };
		configure(stream.iDevice, config);
		volume(stream.iDevice, maximum(stream.iDevice));
		stream.iFrequency = i ? 940 : 880;
		stream.iRate = 48000;
		stream.iRemaining = 48000 * 20;
		stream.iSubmit = submit;
	}
	if (!aWriter) {
		struct TInterfaceProbe {
			TUint32 iUid;
			TInt iDeletingDestructor;
		};
		const TInterfaceProbe interfaces[] = {
			{ 0x101faf46, 2 }, { 0x101faf92, 3 },
			{ 0x10203837, 1 }, { 0x10203836, 1 }, { 0x10207aa8, 1 }, { 0x10203827, 1 },
			{ 0x101fafd9, 1 }, { 0x10200018, 1 }
		};
		for (TInt i = 0; i < TInt(sizeof(interfaces) / sizeof(interfaces[0])); ++i) {
			const TInterfaceProbe& probe = interfaces[i];
			CBase* proxy = get(streams[0].iDevice, TUid::Uid(probe.iUid));
			RDebug::Print(_L("DevSound interface %08x available %d"), probe.iUid, proxy != NULL);
			if (proxy) {
				TCommand* methods = *reinterpret_cast<TCommand**>(proxy);
				methods[probe.iDeletingDestructor](proxy);
			}
		}
	}
	for (TInt n = 0; n < 2; ++n) {
		TInt i = n ^ aInterface;
		eq[i] = get(streams[i].iDevice, TUid::Uid(0x1020382a));
		if (!eq[i])
			User::Leave(KErrNotSupported);
		CleanupStack::PushL(eq[i]);
	}
	CBase* first = eq[aWriter];
	CBase* second = eq[1 - aWriter];
	TInt gain = aWriter ? -600 : 600;
	RDebug::Print(_L("EQ writer %d interface %d play %d"), aWriter, aInterface, aPlay);
	typedef void (*TRange)(CBase*, TInt&, TInt&);
	typedef TInt (*TField)(CBase*, TInt8);
	TRange range = reinterpret_cast<TRange>(effect.Lookup(4));
	TGet count = reinterpret_cast<TGet>(effect.Lookup(21));
	TField center = reinterpret_cast<TField>(effect.Lookup(22));
	TField crossover = reinterpret_cast<TField>(effect.Lookup(23));
	TField width = reinterpret_cast<TField>(effect.Lookup(26));
	if (!range || !count || !center || !crossover || !width)
		User::Leave(KErrNotSupported);
	TInt low, high;
	range(first, low, high);
	RDebug::Print(_L("EQ limits %d %d"), low, high);
	for (TInt i = 1; i <= count(first); ++i)
		RDebug::Print(_L("EQ band %d center %d width %d crossover %d"), i, center(first, i), width(first, i), crossover(first, i));
	play(streams[aPlay].iDevice);
	play(streams[1 - aPlay].iDevice);
	TGet rights = reinterpret_cast<TGet>(base.Lookup(11));
	TGet enabled = reinterpret_cast<TGet>(base.Lookup(12));
	TField level = reinterpret_cast<TField>(effect.Lookup(25));
	if (!rights || !enabled || !level)
		User::Leave(KErrNotSupported);
	for (TInt phase = 0; phase < (aWriter ? 3 : 8); ++phase) {
		TInt result = KErrNone;
		if (phase == 1) {
			band(first, 3, gain);
			TRAP(result, enable(first));
		} else if (phase == 2 || phase == 4 || phase == 6) {
			band(second, 3, -gain);
			TRAP(result, enable(second));
		} else if (phase == 3) {
			TRAP(result, disable(first));
		} else if (phase == 5) {
			CleanupStack::Pop(second);
			CleanupStack::PopAndDestroy(first);
			eq[aWriter] = NULL;
			CleanupStack::PushL(second);
		} else if (phase == 7) {
			TRAP(result, disable(second));
		}
		RDebug::Print(_L("EQ phase %d result %d tick %u"), phase, result, User::NTickCount());
		RunFor(*timer, 1800000);
		for (TInt i = 0; i < 2; ++i) {
			User::LeaveIfError(streams[i].iError);
			if (eq[i])
				RDebug::Print(_L("Client %d rights %d enable %d level %d"), i, rights(eq[i]), enabled(eq[i]), level(eq[i], 3));
		}
	}
	CleanupStack::PopAndDestroy(aWriter ? 2 : 1);
	for (TInt i = 1; i >= 0; --i) {
		stop(streams[i].iDevice);
		CleanupStack::PopAndDestroy(streams[i].iDevice);
	}
	CleanupStack::PopAndDestroy(4);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	TRAPD(r, CheckL(0, 0, 0); CheckL(1, 0, 0); CheckL(1, 1, 0); CheckL(1, 0, 1));
	CActiveScheduler::Install(NULL);
	delete cleanup;
	RDebug::Print(_L("EqScope regression result %d"), r);
	return r;
}
