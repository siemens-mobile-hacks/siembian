#include <e32base.h>
#include <e32debug.h>
#include <e32hal.h>

#include <e32svr.h>
#include <u32hal.h>
#include "../sound_hal.h"
#include "../../../drivers/isi/test/isc.h"

#include "pcm_observer.h"

class TStreamObserver {
public:
	virtual void MaoscOpenComplete(TInt aError) {
		iOpen = aError;
		CActiveScheduler::Stop();
	}
	virtual void MaoscBufferCopied(TInt aError, const TDesC8& aBuffer) {
		if (aError || &aBuffer != iBuffer || iCopied) {
			iComplete = aError ? aError : KErrCorrupt;
			CActiveScheduler::Stop();
			return;
		}
		iCopied = ETrue;
	}
	virtual void MaoscPlayComplete(TInt aError) {
		iComplete = aError;
		CActiveScheduler::Stop();
	}
	const TDesC8* iBuffer;
	TInt iOpen;
	TInt iComplete;
	TBool iCopied;
};

class COutputStream : public CBase {
public:
	virtual void SetAudioPropertiesL(TInt aRate, TInt aChannels) = 0;
	virtual void Open(TAny* aSettings) = 0;
	virtual TInt MaxVolume() = 0;
	virtual TInt Volume() = 0;
	virtual void SetVolume(TInt aVolume) = 0;
	virtual void SetPriority(TInt aPriority, TInt aPreference) = 0;
	virtual void WriteL(const TDesC8& aData) = 0;
	virtual void Stop() = 0;
};

static void CheckStreamL(CPeriodic& aTimer) {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MediaClientAudioStream.dll")));
	CleanupClosePushL(dll);
	typedef COutputStream* (*TNew)(TStreamObserver&);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(3));
	if (!create)
		User::Leave(KErrNotSupported);

	TInt frames = 96000 + 137;
	HBufC8* pcm = HBufC8::NewMaxLC(frames * 4);
	TInt16* samples = reinterpret_cast<TInt16*>(const_cast<TUint8*>(pcm->Ptr()));
	for (TInt i = 0; i < frames; ++i) {
		samples[i * 2] = i % 48 < 24 ? 1000 : -1000;
		samples[i * 2 + 1] = i % 24 < 12 ? 1000 : -1000;
	}
	TStreamObserver observer;
	observer.iCopied = EFalse;
	observer.iBuffer = pcm;
	observer.iOpen = KErrTimedOut;
	observer.iComplete = KErrTimedOut;
	COutputStream* stream = create(observer);
	CleanupStack::PushL(stream);
	stream->Open(NULL);
	RunFor(aTimer, 5000000);
	RDebug::Print(_L("Stream open %d"), observer.iOpen);
	User::LeaveIfError(observer.iOpen);
	stream->SetAudioPropertiesL(0x10000, 0x04000000);
	stream->SetVolume(stream->MaxVolume());
	stream->WriteL(*pcm);
	RunFor(aTimer, 300000);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
	TInt rate = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
	if (observer.iComplete == KErrTimedOut)
		RunFor(aTimer, 6000000);
	RDebug::Print(_L("Stream %d Hz copied %d result %d"), rate, observer.iCopied, observer.iComplete);
	if (rate != 48000 || !observer.iCopied || observer.iComplete != KErrUnderflow)
		User::Leave(KErrCorrupt);
	stream->Stop();
	CleanupStack::PopAndDestroy(3);
}

_LIT(KOpening, "opening");
_LIT(KHoldBuffer, "hold-buffer");
_LIT(KDraining, "draining");

class RTestSession : public RSessionBase {
public:
	TInt CheckClients(RServer2 aServer) {
		TInt result = CreateSession(aServer, TVersion(8, 0, 1), 3);
		if (result != KErrNone)
			return result;
		RTestSession peer;
		result = peer.CreateSession(aServer, TVersion(8, 0, 1), 3);
		if (result == KErrNone) {
			TBuf8<104> settings;
			settings.FillZ(104);
			settings[0] = 1;
			result = SendReceive(0, TIpcArgs(0, &settings));
			TRequestStatus pending;
			TBuf8<16> buffer;
			SendReceive(19, TIpcArgs(0, 0, &buffer), pending);
			TInt cancel = SendReceive(20, TIpcArgs());
			User::WaitForRequest(pending);
			if (cancel || pending != KErrCancel)
				result = KErrCorrupt;
			Close();
			if (result == KErrNone)
				result = peer.SendReceive(0, TIpcArgs(0, &settings));
			peer.Close();
		} else {
			Close();
		}
		return result;
	}

	void ExitDuringPlaybackL(const TDesC& aStage) {
		TBuf8<104> settings;
		settings.FillZ(104);
		settings[0] = 1;
		User::LeaveIfError(SendReceive(0, TIpcArgs(0, &settings)));
		TBuf8<16> buffer;
		TRequestStatus ready;
		SendReceive(19, TIpcArgs(0, 0, &buffer), ready);
		TInt result = SendReceive(25, TIpcArgs());
		if (!result && aStage == KOpening)
			User::Exit(KErrNone);
		if (result != KErrNone)
			SendReceive(20, TIpcArgs());
		User::WaitForRequest(ready);
		User::LeaveIfError(result);
		User::LeaveIfError(ready.Int());
		if (ready.Int() == 0 || buffer.Length() != 16 || buffer[12] != 1)
			User::Leave(KErrCorrupt);
		if (aStage == KDraining) {
			RChunk chunk;
			chunk.SetHandle(ready.Int());
			Mem::FillZ(chunk.Base(), 2048);
			buffer[4] = 1;
			User::LeaveIfError(SendReceive(27, TIpcArgs(0, &buffer)));
		}
		User::Exit(KErrNone);
	}

	void CheckRestartL() {
		TBuf8<104> settings;
		settings.FillZ(104);
		settings[0] = 1;
		User::LeaveIfError(SendReceive(0, TIpcArgs(0, &settings)));
		TBuf8<15> shortBuffer;
		if (SendReceive(19, TIpcArgs(0, 0, &shortBuffer)) != KErrArgument)
			User::Leave(KErrCorrupt);

		TBuf8<16> buffer;
		for (TInt attempt = 0; attempt < 2; ++attempt) {
			User::LeaveIfError(SendReceive(25, TIpcArgs()));
			if (!attempt) {
				TPtr8 invalid(NULL, 0, 16);
				if (SendReceive(19, TIpcArgs(0, 0, &invalid)) != KErrBadDescriptor)
					User::Leave(KErrCorrupt);
			}
			TInt handle = SendReceive(19, TIpcArgs(0, 0, &buffer));
			User::LeaveIfError(handle);
			if (!handle)
				User::Leave(KErrCorrupt);
			RChunk chunk;
			chunk.SetHandle(handle);
			CleanupClosePushL(chunk);
			if (buffer.Length() != 16 || buffer[12] != 1)
				User::Leave(KErrCorrupt);

			TRequestStatus refill;
			TRequestStatus error;
			SendReceive(19, TIpcArgs(0, 0, &buffer), refill);
			SendReceive(21, TIpcArgs(), error);
			TInt stop = SendReceive(29, TIpcArgs());
			TBool cancelled = refill == KErrCancel && error == KErrCancel;
			SendReceive(20, TIpcArgs());
			SendReceive(22, TIpcArgs());
			User::WaitForRequest(refill);
			User::WaitForRequest(error);
			CleanupStack::PopAndDestroy(&chunk);
			User::LeaveIfError(stop);
			if (!cancelled || SendReceive(27, TIpcArgs(0, &buffer)) != KErrNotReady)
				User::Leave(KErrCorrupt);
		}
	}

	void CheckMixerAccessL() {
		TInt result = CreateSession(_L("!SimbaPlayback"), TVersion(), 3);
		Close();
		if (result != KErrPermissionDenied)
			User::Leave(KErrCorrupt);
	}

	void CheckL() {
		TBuf8<105> settings;
		settings.FillZ(103);
		TInt shortInput = SendReceive(0, TIpcArgs(0, &settings));
		settings.FillZ(105);
		TInt longInput = SendReceive(0, TIpcArgs(0, &settings));
		settings.FillZ(104);
		settings[0] = 3;
		if (SendReceive(1, TIpcArgs(0, &settings)) != KErrNotSupported)
			User::Leave(KErrCorrupt);
		const TUint32 control = 0x10206593;
		Mem::Copy(&settings[4], &control, sizeof(control));
		User::LeaveIfError(SendReceive(1, TIpcArgs(0, &settings)));
		TInt record = SendReceive(26, TIpcArgs());
		RDebug::Print(_L("Record without UserEnvironment %d"), record);
		if (record != KErrPermissionDenied)
			User::Leave(KErrCorrupt);
		settings.FillZ(104);
		settings[0] = 3;
		const TUint32 amr = 0x524d4120;
		Mem::Copy(&settings[8], &amr, sizeof(amr));
		User::LeaveIfError(SendReceive(3, TIpcArgs(0, &settings)));
		if (SendReceive(26, TIpcArgs()) != KErrPermissionDenied || SendReceive(28, TIpcArgs()) != KErrPermissionDenied)
			User::Leave(KErrCorrupt);
		TInt unsupported = SendReceive(999, TIpcArgs());
		const TInt priority[] = { 7, 1, 1, 0 };
		TPtrC8 package(reinterpret_cast<const TUint8*>(priority), sizeof(priority));
		User::LeaveIfError(SendReceive(46, TIpcArgs(0, &package)));
		TBuf8<16> buffer;
		TRequestStatus first;
		TRequestStatus second;
		SendReceive(19, TIpcArgs(0, 0, &buffer), first);
		SendReceive(19, TIpcArgs(0, 0, &buffer), second);
		TInt cancel = SendReceive(20, TIpcArgs());
		User::WaitForRequest(first);
		User::WaitForRequest(second);
		RDebug::Print(_L("IPC inputs %d %d unknown %d events %d %d cancel %d"),
			shortInput, longInput, unsupported, first.Int(), second.Int(), cancel);
		if (shortInput != KErrArgument || longInput != KErrArgument || unsupported != KErrNotSupported ||
			first != KErrCancel || second != KErrInUse || cancel != KErrNone) {
			User::Leave(KErrCorrupt);
		}
	}
};

struct TLaunch {
	TProcessId iClient;
	TAny* iParent;
	RServer2* iHandle;
	TThreadFunction iStart;
};

static TInt StartWithoutMemory(TAny* aData) {
	TLaunch& launch = *static_cast<TLaunch*>(aData);
	while (User::Alloc(1)) {}
	return launch.iStart(aData);
}

static void CheckHostL() {
	RLibrary library;
	User::LeaveIfError(library.Load(_L("MmfDevSoundServer.dll")));
	CleanupClosePushL(library);
	TThreadFunction start = reinterpret_cast<TThreadFunction>(library.Lookup(1));
	if (!start)
		User::Leave(KErrNotSupported);
	for (TInt attempt = 0; attempt < 2; ++attempt) {
		RServer2 handle;
		TLaunch launch = { RProcess().Id(), NULL, &handle, start };
		RThread thread;
		User::LeaveIfError(thread.Create(KNullDesC, attempt ? start : StartWithoutMemory,
			KDefaultStackSize, 0x4000, 0x4000, &launch));
		CleanupClosePushL(thread);
		TRequestStatus ready;
		TRequestStatus exited;
		thread.Rendezvous(ready);
		thread.Logon(exited);
		thread.Resume();
		User::WaitForRequest(ready);
		TBool published = handle.Handle() != 0;
		RTestSession session;
		TInt result = ready.Int();
		if (result == KErrNone && published)
			result = session.CheckClients(handle);
		User::WaitForRequest(exited);
		TInt expected = attempt ? KErrNone : KErrNoMemory;
		RDebug::Print(_L("DevSound ready %d published %d clients %d exit %d"), ready.Int(), published, result, exited.Int());
		if (ready != expected || published != attempt || result != expected || exited != expected || thread.ExitType() != EExitKill)
			User::Leave(KErrCorrupt);
		CleanupStack::PopAndDestroy(&thread);
	}
	CleanupStack::PopAndDestroy(&library);
}

static void CheckIpcL(const TDesC& aStage) {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFAudioServerProxy.dll")));
	CleanupClosePushL(dll);
	typedef TInt (*TOpen)(RSessionBase*);
	TOpen connect = reinterpret_cast<TOpen>(dll.Lookup(3));
	TOpen open = reinterpret_cast<TOpen>(dll.Lookup(2));
	if (!connect || !open)
		User::Leave(KErrNotSupported);
	RSessionBase host;
	User::LeaveIfError(connect(&host));
	CleanupClosePushL(host);
	RTestSession session;
	TInt handle = open(&host);
	User::LeaveIfError(handle);
	session.SetHandle(handle);
	CleanupClosePushL(session);
	if (aStage.Length())
		session.ExitDuringPlaybackL(aStage);
	session.CheckL();
	session.CheckRestartL();
	CleanupStack::PopAndDestroy(3);
}

static void CheckExitL(const TDesC& aStage) {
	RProcess child;
	User::LeaveIfError(child.Create(_L("Z:\\sys\\bin\\sysstart.exe"), aStage));
	CleanupClosePushL(child);
	TRequestStatus exited;
	child.Logon(exited);
	child.Resume();
	User::WaitForRequest(exited);
	TBool released = child.ExitType() == EExitKill && exited.Int() == KErrNone;
	CleanupStack::PopAndDestroy(&child);
	if (!released)
		User::Leave(KErrCorrupt);
	RDebug::Print(_L("Client exited during %S"), &aStage);
}

static void CheckEqualizerL(
	RLibrary& aDevSound,
	TObserver& aObserver,
	CPeriodic& aTimer,
	TCommand aPlay,
	TCommand aStop,
	TInt (*aPlayed)(CBase*)
) {
	RLibrary effect;
	User::LeaveIfError(effect.Load(_L("AudioEqualizerEffect.dll")));
	CleanupClosePushL(effect);
	RLibrary base;
	User::LeaveIfError(base.Load(_L("EffectBase.dll")));
	CleanupClosePushL(base);
	typedef CBase* (*TInterface)(CBase*, TUid);
	TInterface get = reinterpret_cast<TInterface>(aDevSound.Lookup(14));
	if (!get)
		User::Leave(KErrNotSupported);
	CBase* eq = get(aObserver.iDevice, TUid::Uid(0x1020382a));
	if (!eq)
		User::Leave(KErrNotSupported);
	CleanupStack::PushL(eq);
	typedef void (*TBand)(CBase*, TInt8, TInt);
	TBand band = reinterpret_cast<TBand>(effect.Lookup(5));
	TCommand enable = reinterpret_cast<TCommand>(base.Lookup(3));
	TCommand disable = reinterpret_cast<TCommand>(base.Lookup(4));
	typedef TUint8 (*TCount)(CBase*);
	TCount count = reinterpret_cast<TCount>(effect.Lookup(21));
	if (!band || !enable || !disable || !count || count(eq) != 5)
		User::Leave(KErrCorrupt);
	band(eq, 3, 600);
	aObserver.iFrequency = 1100;
	aObserver.iError = KErrTimedOut;
	TInt frames = aObserver.iRate * 9;
	aObserver.iRemaining = frames;
	aPlay(aObserver.iDevice);
	RunFor(aTimer, 1700000);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
	RunFor(aTimer, 4000000);
	enable(eq);
	RunFor(aTimer, 1500000);
	disable(eq);
	RunFor(aTimer, 4000000);
	if (aObserver.iError != KErrUnderflow || aPlayed(aObserver.iDevice) != frames)
		User::Leave(KErrCorrupt);
	aStop(aObserver.iDevice);
	CleanupStack::PopAndDestroy(3);
	RDebug::Print(_L("Equalizer %d Hz complete"), aObserver.iRate);
}

static void CheckL() {
	CheckHostL();
	CheckIpcL(KNullDesC);
	CheckExitL(KOpening);
	CheckExitL(KHoldBuffer);
	CheckExitL(KDraining);
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFDevSound.dll")));
	CleanupClosePushL(dll);
	typedef CBase* (*TNew)();
	typedef void (*TInit)(CBase*, TObserver&, TInt);
	typedef TInt (*TGet)(CBase*);
	typedef void (*TSet)(CBase*, TInt);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(27));
	TInit init = reinterpret_cast<TInit>(dll.Lookup(6));
	TGet played = reinterpret_cast<TGet>(dll.Lookup(10));
	TGet volume = reinterpret_cast<TGet>(dll.Lookup(30));
	TGet maximum = reinterpret_cast<TGet>(dll.Lookup(34));
	TSet set = reinterpret_cast<TSet>(dll.Lookup(37));
	typedef void (*TConfigure)(CBase*, const TFormat&);
	TConfigure configure = reinterpret_cast<TConfigure>(dll.Lookup(3));
	TCommand play = reinterpret_cast<TCommand>(dll.Lookup(35));
	typedef void (*TSetPriority)(CBase*, const TInt*);
	TSetPriority priority = reinterpret_cast<TSetPriority>(dll.Lookup(25));
	if (!priority)
		User::Leave(KErrNotSupported);
	typedef void (*TGetBalance)(CBase*, TInt&, TInt&);
	typedef void (*TSetBalance)(CBase*, TInt, TInt);
	TGetBalance getBalance = reinterpret_cast<TGetBalance>(dll.Lookup(15));
	TSetBalance setBalance = reinterpret_cast<TSetBalance>(dll.Lookup(18));
	if (!getBalance || !setBalance)
		User::Leave(KErrNotSupported);
	TCommand pause = reinterpret_cast<TCommand>(dll.Lookup(29));
	TCommand stop = reinterpret_cast<TCommand>(dll.Lookup(28));
	TCommand submit = reinterpret_cast<TCommand>(dll.Lookup(33));
	if (!pause || !played || !create || !init || !volume || !maximum || !set || !configure || !play || !stop || !submit)
		User::Leave(KErrNotSupported);

	typedef void (*TGetTypes)(CBase*, RArray<TUint32>&, const TInt*);
	TGetTypes types = reinterpret_cast<TGetTypes>(dll.Lookup(43));
	if (!types)
		User::Leave(KErrNotSupported);
	TObserver observers[5] = {};
	CBase* clients[5];
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
	CleanupStack::PushL(timer);
	for (TInt i = 0; i < 2; ++i) {
		clients[i] = create();
		CleanupStack::PushL(clients[i]);
		observers[i].iError = KErrTimedOut;
		init(clients[i], observers[i], 1);
		RunFor(*timer, 5000000);
		User::LeaveIfError(observers[i].iError);
		if (!i) {
			RArray<TUint32> formats;
			CleanupClosePushL(formats);
			const TInt settings[] = { 0, 0, 1, 0 };
			types(clients[i], formats, settings);
			if (formats.Count() != 3 || formats[0] != 0x36315020 || formats[1] != 0x33504d20 || formats[2] != 0x524d4120)
				User::Leave(KErrCorrupt);
			formats.Reset();
			TGetTypes outputs = reinterpret_cast<TGetTypes>(dll.Lookup(44));
			if (!outputs)
				User::Leave(KErrNotSupported);
			const TInt recordSettings[] = { 0, 0, 3, 0 };
			outputs(clients[i], formats, recordSettings);
			if (formats.Count() != 2 || formats[0] != 0x36315020 || formats[1] != 0x524d4120)
				User::Leave(KErrCorrupt);
			CleanupStack::PopAndDestroy(&formats);
		}
		TInt limit = maximum(clients[i]);
		RDebug::Print(_L("Client %d max %d"), i, limit);
		if (limit < 2)
			User::Leave(KErrCorrupt);
		set(clients[i], i + 1);
	}
	for (TInt i = 1; i >= 0; --i) {
		if (volume(clients[i]) != i + 1)
			User::Leave(KErrCorrupt);
		TObserver& observer = observers[i];
		observer.iRate = i ? 44100 : 48000;
		TInt total = observer.iRate * 2 + 137;
		observer.iDevice = clients[i];
		observer.iSubmit = submit;
		TFormat config = { i ? 32 : 64, 2, 2, 4096 };
		configure(clients[i], config);
		set(clients[i], maximum(clients[i]));
		CheckEqualizerL(dll, observers[i], *timer, play, stop, played);
		observer.iRemaining = total;
		observer.iFrequency = i ? 1000 : 1500;
		observer.iError = KErrNone;
		observer.iPhase[0] = observer.iPhase[1] = 0;
		play(clients[i]);
		RunFor(*timer, 350000);
		User::LeaveIfError(observer.iError);
		User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
		TInt position = played(clients[i]);
		RDebug::Print(_L("Progress %d of %d"), position, total);
		if (position <= 0 || position >= total)
			User::Leave(KErrCorrupt);
		TInt rate = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
		RTestSession outsider;
		outsider.CheckMixerAccessL();
		pause(clients[i]);
		RunFor(*timer, 200000);
		TInt paused = played(clients[i]);
		RunFor(*timer, 200000);
		if (paused < position || played(clients[i]) != paused)
			User::Leave(KErrCorrupt);
		RDebug::Print(_L("Paused at %d"), paused);
		TInt left = 0;
		TInt right = 0;
		TInt balance = i ? 25 : 75;
		set(clients[i], 7);
		if (volume(clients[i]) != 7)
			User::Leave(KErrCorrupt);
		setBalance(clients[i], balance, 100 - balance);
		getBalance(clients[i], left, right);
		RDebug::Print(_L("Balance %d %d"), left, right);
		if (left != balance || right != 100 - balance)
			User::Leave(KErrCorrupt);
		play(clients[i]);
		observer.iError = KErrTimedOut;
		RunFor(*timer, 5000000);
		TInt final = played(clients[i]);
		RDebug::Print(_L("Stereo %d Hz final %d result %d"), rate, final, observer.iError);
		if (observer.iError != KErrUnderflow || observer.iRemaining || final != total)
			User::Leave(KErrCorrupt);
		stop(clients[i]);
		if (rate != observer.iRate)
			User::Leave(KErrCorrupt);
		User::After(300000);

		setBalance(clients[i], 50, 50);
		set(clients[i], 10);
		observer.iFrequency = 1700;
		observer.iRemaining = rate * 6 + rate / 2;
		observer.iError = KErrTimedOut;
		play(clients[i]);
		RunFor(*timer, 300000);
		User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
		RunFor(*timer, 600000);
		TInt previous = played(clients[i]);
		for (TInt step = 0; step <= 10; ++step) {
			set(clients[i], step);
			RunFor(*timer, 150000);
			User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
			RunFor(*timer, 250000);
			TInt current = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
			TInt gain = UserSvr::HalFunction(EHalGroupSound, 0x82, NULL, NULL);
			RDebug::Print(_L("Speaker gain %d %d %d"), rate, step, gain);
			TInt position = played(clients[i]);
			if (volume(clients[i]) != step || current != rate || observer.iError != KErrTimedOut || position <= previous)
				User::Leave(KErrCorrupt);
			previous = position;
		}
		RunFor(*timer, 2000000);
		if (observer.iError != KErrUnderflow || played(clients[i]) != rate * 6 + rate / 2)
			User::Leave(KErrCorrupt);
		stop(clients[i]);
		set(clients[i], 7);
		User::After(300000);
	}
	CheckStreamL(*timer);
	User::After(300000);

	TFormat stereo = { 64, 2, 2, 4096 };
	const TInt totals[] = { 96000 + 137, 240000 + 73 };
	for (TInt i = 0; i < 2; ++i) {
		TObserver& observer = observers[i];
		observer.iRate = 48000;
		observer.iFrequency = i ? 1250 : 750;
		observer.iPhase[0] = observer.iPhase[1] = 0;
		observer.iRemaining = totals[i];
		observer.iError = KErrTimedOut;
		configure(clients[i], stereo);
		setBalance(clients[i], 50, 50);
		const TInt settings[] = { i ? 21 : 7, i ? 2 : 1, 1, 0 };
		priority(clients[i], settings);
		play(clients[i]);
		if (!i)
			RunFor(*timer, 400000);
	}
	RunFor(*timer, 300000);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
	RunFor(*timer, 900000);
	pause(clients[0]);
	RunFor(*timer, 200000);
	TInt paused = played(clients[0]);
	TInt survivor = played(clients[1]);
	RunFor(*timer, 700000);
	if (paused <= 0 || paused != played(clients[0]) || played(clients[1]) <= survivor)
		User::Leave(KErrCorrupt);
	set(clients[0], 0);
	play(clients[0]);
	for (TInt i = 0; i < 2; ++i) {
		RunFor(*timer, 5000000);
		TInt final = played(clients[i]);
		RDebug::Print(_L("Mixed %d final %d result %d"), i, final, observers[i].iError);
		if (observers[i].iError != KErrUnderflow || observers[i].iRemaining || final != totals[i])
			User::Leave(KErrCorrupt);
		stop(clients[i]);
	}

	TFormat mono = { 1, 2, 1, 2048 };
	TFormat cd = { 32, 2, 2, 4096 };
	const TInt rates[] = { 8000, 48000, 44100 };
	const TInt frequencies[] = { 800, 1100, 1370 };
	TFormat formats[] = { mono, stereo, cd };
	const TInt pairs[][2] = { { 0, 1 }, { 1, 0 }, { 2, 1 }, { 1, 2 }, { 2, 0 } };
	for (TInt trial = 0; trial < TInt(sizeof(pairs) / sizeof(pairs[0])); ++trial) {
		User::After(300000);
		TInt frames[2];
		for (TInt i = 0; i < 2; ++i) {
			TInt format = pairs[trial][i];
			TObserver& observer = observers[i];
			observer.iRate = rates[format];
			observer.iFrequency = frequencies[format];
			observer.iPhase[0] = observer.iPhase[1] = 0;
			frames[i] = observer.iRate * (2 + 2 * i) + 37;
			observer.iEmptyLast = i == 1;
			observer.iRemaining = frames[i];
			observer.iError = KErrTimedOut;
			configure(clients[i], formats[format]);
			set(clients[i], maximum(clients[i]));
			play(clients[i]);
		}
		RunFor(*timer, 300000);
		User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
		for (TInt i = 0; i < 2; ++i) {
			TInt rate = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
			if (rate != (pairs[trial][0] == 2 ? 44100 : 48000))
				User::Leave(KErrCorrupt);
			RunFor(*timer, 5000000);
			TInt final = played(clients[i]);
			RDebug::Print(_L("Combined %d Hz final %d result %d"), observers[i].iRate, final, observers[i].iError);
			if (observers[i].iError != KErrUnderflow || observers[i].iRemaining || final != frames[i])
				User::Leave(KErrCorrupt);
			stop(clients[i]);
			observers[i].iEmptyLast = EFalse;
		}
	}

	User::After(300000);
	for (TInt i = 2; i < 5; ++i) {
		clients[i] = create();
		CleanupStack::PushL(clients[i]);
		observers[i].iError = KErrTimedOut;
		init(clients[i], observers[i], 1);
		RunFor(*timer, 5000000);
		User::LeaveIfError(observers[i].iError);
	}
	const TInt tones[] = { 500, 710, 830, 970, 1130 };
	const TInt seconds[] = { 2, 4, 5, 6, 8 };
	TInt lengths[5];
	for (TInt i = 0; i < 5; ++i) {
		TObserver& observer = observers[i];
		observer.iRate = i ? 48000 : 8000;
		observer.iFrequency = tones[i];
		observer.iPhase[0] = observer.iPhase[1] = 0;
		lengths[i] = observer.iRate * seconds[i] + 37;
		observer.iRemaining = lengths[i];
		observer.iError = KErrTimedOut;
		observer.iDevice = clients[i];
		observer.iSubmit = submit;
		configure(clients[i], i ? stereo : mono);
		set(clients[i], maximum(clients[i]));
	}
	play(clients[4]);
	RunFor(*timer, 600000);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
	RunFor(*timer, 500000);
	TInt first = played(clients[4]);
	if (first <= 0)
		User::Leave(KErrCorrupt);
	play(clients[3]);
	RunFor(*timer, 100000);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
	RunFor(*timer, 400000);
	if (played(clients[3]) <= 0 || played(clients[4]) <= first)
		User::Leave(KErrCorrupt);
	for (TInt i = 0; i < 3; ++i)
		play(clients[i]);
	RunFor(*timer, 300000);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
	TInt positions[5] = {};
	TInt minimumFree = KMaxTInt;
	for (TInt tick = 0; tick < 18; ++tick) {
		RunFor(*timer, 100000);
		TMemoryInfoV1Buf memory;
		User::LeaveIfError(UserHal::MemoryInfo(memory));
		minimumFree = Min(minimumFree, memory().iFreeRamInBytes);
		for (TInt i = 0; i < 5; ++i) {
			if (observers[i].iError != KErrTimedOut)
				User::Leave(KErrCorrupt);
			TInt position = played(clients[i]);
			if (i == 0 && tick > 10) {
				if (position != positions[i])
					User::Leave(KErrCorrupt);
			} else if ((i || tick <= 8) && position <= positions[i]) {
				User::Leave(KErrCorrupt);
			}
			positions[i] = position;
		}
		if (tick == 8)
			pause(clients[0]);
	}
	RDebug::Print(_L("Five clients minimum free RAM %d"), minimumFree);
	set(clients[0], 0);
	play(clients[0]);
	for (TInt i = 0; i < 5; ++i) {
		RunFor(*timer, 5000000);
		TInt final = played(clients[i]);
		RDebug::Print(_L("Five client %d final %d result %d"), i, final, observers[i].iError);
		if (observers[i].iError != KErrUnderflow || observers[i].iRemaining || final != lengths[i])
			User::Leave(KErrCorrupt);
		stop(clients[i]);
	}
	User::After(300000);
	RIscTest busy;
	User::LeaveIfError(busy.Open(63));
	CleanupClosePushL(busy);
	_LIT8(KSecondaryStop, "\x00\x00\x6c\xe9\x12\x00\x00\x26\x02\x32\x00\x04\x00\x01\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
	if (busy.Send(KSecondaryStop) != KErrPermissionDenied)
		User::Leave(KErrCorrupt);

	TInt previous = 0;
	for (TInt pass = 0; pass < 4; ++pass) {
		TInt i = pass ? 1 : 0;
		TObserver& observer = observers[i];
		observer.iRate = 48000;
		static const TInt frequencies[] = { 600, 900, 1100, 1307 };
		observer.iFrequency = frequencies[pass];
		observer.iPhase[0] = observer.iPhase[1] = 0;
		observer.iRemaining = 48000 * (pass ? 2 : 8) + 37;
		observer.iError = KErrTimedOut;
		configure(clients[i], stereo);
		set(clients[i], maximum(clients[i]));
		play(clients[i]);
		RunFor(*timer, pass ? 1400000 : 800000);
		if (observer.iError != KErrTimedOut || played(clients[0]) <= previous || played(clients[i]) <= 0)
			User::Leave(KErrCorrupt);
		previous = played(clients[0]);
		if (!pass) {
			User::LeaveIfError(UserSvr::HalFunction(EHalGroupSound, 0x81, NULL, NULL));
			continue;
		}
		if (pass == 3) {
			RunFor(*timer, 3000000);
			if (observer.iError != KErrUnderflow || played(clients[i]) != 96037)
				User::Leave(KErrCorrupt);
		}
		stop(clients[i]);
		if (pass == 1)
			CleanupStack::PopAndDestroy(&busy);
		RunFor(*timer, 300000);
	}
	RunFor(*timer, 5000000);
	if (observers[0].iError != KErrUnderflow || played(clients[0]) != 384037)
		User::Leave(KErrCorrupt);
	stop(clients[0]);
	User::After(300000);
	CleanupStack::PopAndDestroy(7);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	TBuf<32> command;
	if (User::CommandLineLength() <= command.MaxLength())
		User::CommandLine(command);
	if (command == KOpening || command == KHoldBuffer || command == KDraining) {
		TRAPD(error, CheckIpcL(command));
		delete cleanup;
		return error ? error : KErrCorrupt;
	}
	TRAPD(r, CheckL());
	CActiveScheduler::Install(NULL);
	delete cleanup;
	RDebug::Print(_L("DevSession regression result %d"), r);
	return r;
}
