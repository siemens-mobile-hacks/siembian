#include <e32base.h>
#include <e32debug.h>

class TAudioObserver {
public:
	virtual void MapcInitComplete(TInt aError, const TTimeIntervalMicroSeconds& aDuration) {
		iError = aError;
		iDuration = aDuration.Int64();
		CActiveScheduler::Stop();
	}
	virtual void MapcPlayComplete(TInt aError) {
		iError = aError;
		iPlayed = ETrue;
		CActiveScheduler::Stop();
	}
	TInt iError;
	TInt64 iDuration;
	TBool iPlayed;
};

class CAudioPlayer : public CBase {
public:
	virtual void Play() = 0;
	virtual void Stop() = 0;
	virtual TInt SetVolume(TInt aVolume) = 0;
	virtual void SetRepeats(TInt, const TTimeIntervalMicroSeconds&) = 0;
	virtual void SetVolumeRamp(const TTimeIntervalMicroSeconds&) = 0;
	virtual const TTimeIntervalMicroSeconds& Duration() = 0;
	virtual TInt MaxVolume() = 0;
};

typedef CAudioPlayer* (*TNewPlayer)(const TDesC&, TAudioObserver&, TInt, TInt, TAny*);
typedef TInt (*TGetLevel)(CAudioPlayer*, TInt&);
typedef TInt (*TSetBalance)(CAudioPlayer*, TInt);
typedef const TAny* (*TControllerInfo)(CAudioPlayer*);
typedef TUid (*TControllerUid)(const TAny*);
typedef TInt (*TPause)(CAudioPlayer*);
typedef TInt (*TPosition)(CAudioPlayer*, TTimeIntervalMicroSeconds&);

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MediaClientAudio.dll")));
	CleanupClosePushL(dll);
	TNewPlayer create = reinterpret_cast<TNewPlayer>(dll.Lookup(19));
	TGetLevel volume = reinterpret_cast<TGetLevel>(dll.Lookup(40));
	TGetLevel balance = reinterpret_cast<TGetLevel>(dll.Lookup(11));
	TSetBalance setBalance = reinterpret_cast<TSetBalance>(dll.Lookup(13));
	RLibrary framework;
	CleanupClosePushL(framework);
	User::LeaveIfError(framework.Load(_L("MMFControllerFramework.dll")));
	TControllerInfo info = reinterpret_cast<TControllerInfo>(dll.Lookup(33));
	TControllerUid uid = reinterpret_cast<TControllerUid>(framework.Lookup(177));
	TPause pause = reinterpret_cast<TPause>(dll.Lookup(37));
	TPosition position = reinterpret_cast<TPosition>(dll.Lookup(14));
	if (!create || !volume || !balance || !setBalance || !info || !uid || !pause || !position)
		User::Leave(KErrNotSupported);
	TAudioObserver observer = TAudioObserver();
	CAudioPlayer* player = create(_L("z:\\resource\\simbatest.mid"), observer, 0, 0, NULL);
	CleanupStack::PushL(player);
	CActiveScheduler::Start();
	RDebug::Print(_L("MIDI audio init %d duration %d"), observer.iError, TInt(observer.iDuration));
	User::LeaveIfError(observer.iError);
	TUid controller = uid(info(player));
	RDebug::Print(_L("MIDI audio controller %08x"), controller.iUid);
	if (controller.iUid != TInt(0xe0008876))
		User::Leave(KErrCorrupt);
	if (observer.iDuration != 500000 || player->MaxVolume() != 10)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(player->SetVolume(7));
	TInt level = 0;
	User::LeaveIfError(volume(player, level));
	if (level != 7)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(setBalance(player, -100));
	User::LeaveIfError(balance(player, level));
	if (level != -100)
		User::Leave(KErrCorrupt);
	player->Play();
	User::After(350000);
	User::LeaveIfError(setBalance(player, 100));
	User::LeaveIfError(balance(player, level));
	if (level != 100)
		User::Leave(KErrCorrupt);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (!observer.iPlayed)
		User::Leave(KErrNotReady);
	User::LeaveIfError(setBalance(player, 0));
	User::LeaveIfError(balance(player, level));
	if (level)
		User::Leave(KErrCorrupt);
	observer.iPlayed = EFalse;
	player->Play();
	User::After(350000);
	User::LeaveIfError(pause(player));
	TTimeIntervalMicroSeconds paused;
	User::LeaveIfError(position(player, paused));
	RDebug::Print(_L("MIDI audio paused at %d"), TInt(paused.Int64()));
	if (paused.Int64() <= 0 || paused.Int64() >= observer.iDuration)
		User::Leave(KErrCorrupt);
	player->Play();
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	if (!observer.iPlayed)
		User::Leave(KErrNotReady);
	CleanupStack::PopAndDestroy(3);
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
	RDebug::Print(_L("Audio MIDI regression result %d"), r);
	return r;
}
