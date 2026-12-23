#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "audio_player.h"
#include "../sound_hal.h"

typedef TInt (*TPosition)(CAudioPlayer*, TTimeIntervalMicroSeconds&);
typedef void (*TSetPosition)(CAudioPlayer*, const TTimeIntervalMicroSeconds&);
typedef TInt (*TPause)(CAudioPlayer*);

enum TTrial {
	EControl,
	ESeek,
	ETail,
	EPadded,
	EPause,
	ETrialCount
};

struct TProbe {
	CAudioPlayer* iPlayer;
	TPosition iGet;
	TSetPosition iSet;
	TInt iCount;
	TInt iError;
};

static TInt Sample(TAny* aData) {
	TProbe& probe = *static_cast<TProbe*>(aData);
	TTimeIntervalMicroSeconds position;
	probe.iError = probe.iGet(probe.iPlayer, position);
	if (probe.iError != KErrNone) {
		CActiveScheduler::Stop();
		return 0;
	}
	TInt rate = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
	RDebug::Print(_L("Sample %u %d %d"), User::NTickCount(), TInt(position.Int64()), rate);
	if (probe.iSet && ++probe.iCount == 5) {
		TUint32 before = User::NTickCount();
#ifdef MUSIC_PLAYER_SEEK
		probe.iPlayer->Stop();
#endif
		probe.iSet(probe.iPlayer, TTimeIntervalMicroSeconds(17000000));
#ifdef MUSIC_PLAYER_SEEK
		probe.iPlayer->Play();
#endif
		TUint32 after = User::NTickCount();
		probe.iError = probe.iGet(probe.iPlayer, position);
		if (probe.iError != KErrNone) {
			CActiveScheduler::Stop();
			return 0;
		}
		RDebug::Print(_L("Seek %u %u %d"), before, after, TInt(position.Int64()));
	}
	return 1;
}

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MediaClientAudio.dll")));
	CleanupClosePushL(dll);
	TNewPlayer create = reinterpret_cast<TNewPlayer>(dll.Lookup(19));
	TPosition get = reinterpret_cast<TPosition>(dll.Lookup(14));
	TSetPosition set = reinterpret_cast<TSetPosition>(dll.Lookup(15));
	TPause pause = reinterpret_cast<TPause>(dll.Lookup(37));
	if (!create || !get || !set || !pause)
		User::Leave(KErrNotSupported);

	TInt period;
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL));
	RDebug::Print(_L("Tick period %d"), period);
	_LIT(KTrack, "z:\\resource\\tone.mp3");
	_LIT(KTail, "z:\\resource\\high.mp3");
	_LIT(KPadded, "z:\\resource\\peer.mp3");
	const TDesC* files[] = { &KTrack(), &KTrack(), &KTail(), &KPadded(), &KTail() };
	for (TInt i = 0; i < ETrialCount; ++i) {
		TAudioObserver observer = TAudioObserver();
		CAudioPlayer* player = create(*files[i], observer, 0, 0, NULL);
		CleanupStack::PushL(player);
		while (!observer.iInitialized)
			CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		User::LeaveIfError(player->SetVolume(player->MaxVolume() * 7 / 10));
		TProbe probe = { player, get, i == ESeek ? set : NULL, 0, KErrNone };
		CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityHigh);
		CleanupStack::PushL(timer);
		TUint32 start = User::NTickCount();
		player->Play();
		RDebug::Print(_L("Play %d %u start %u"), i, User::NTickCount(), start);
		if (i == EControl || i == ESeek) {
			timer->Start(1000000, 1000000, TCallBack(Sample, &probe));
		} else if (i == EPause) {
			User::After(750000);
			User::LeaveIfError(pause(player));
			TTimeIntervalMicroSeconds position;
			User::LeaveIfError(get(player, position));
			RDebug::Print(_L("Pause %u %d"), User::NTickCount(), TInt(position.Int64()));
			User::After(500000);
			User::LeaveIfError(get(player, position));
			RDebug::Print(_L("Resume %u %d"), User::NTickCount(), TInt(position.Int64()));
			player->Play();
		}
		while (!observer.iPlayed && probe.iError == KErrNone)
			CActiveScheduler::Start();
		RDebug::Print(_L("Done %u"), User::NTickCount());
		User::LeaveIfError(probe.iError);
		User::LeaveIfError(observer.iError);
		CleanupStack::PopAndDestroy(2);
		User::After(500000);
	}
	CleanupStack::PopAndDestroy(&dll);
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
	RDebug::Print(_L("Position regression result %d"), r);
	return r;
}
