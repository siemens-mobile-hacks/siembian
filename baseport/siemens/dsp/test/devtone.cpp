#include "pcm_observer.h"
#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>

class TToneObserver {
public:
	virtual void InitializeComplete(TInt aError) {
		iError = aError;
		CActiveScheduler::Stop();
	}
	virtual void ToneFinished(TInt aError) {
		iError = aError;
		RDebug::Print(_L("Tone finished %d"), aError);
		CActiveScheduler::Stop();
	}
	virtual void BufferToBeFilled(TAny*) {}
	virtual void PlayError(TInt) {}
	virtual void BufferToBeEmptied(TAny*) {}
	virtual void RecordError(TInt) {}
	virtual void ConvertError(TInt) {}
	virtual void DeviceMessage(TUid, const TDesC8&) {}
	virtual void SendEventToClient(const TAny*) {}
	TInt iError;
};

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MMFDevSound.dll")));
	CleanupClosePushL(dll);
	typedef CBase* (*TNew)();
	typedef void (*TInit)(CBase*, TToneObserver&, TInt);
	typedef void (*TStop)(CBase*);
	typedef void (*TSet)(CBase*, TInt);
	typedef void (*TTone)(CBase*, TInt, const TTimeIntervalMicroSeconds&);
	typedef void (*TDual)(CBase*, TInt, TInt, const TTimeIntervalMicroSeconds&);
	typedef void (*TLengths)(CBase*, TInt&, TInt&, TInt&);
	typedef void (*TRepeats)(CBase*, TInt, const TTimeIntervalMicroSeconds&);
	typedef void (*TSequence)(CBase*, const TDesC8&);
	typedef void (*TDigits)(CBase*, const TDesC&);
	TNew create = reinterpret_cast<TNew>(dll.Lookup(27));
	TInit init = reinterpret_cast<TInit>(dll.Lookup(6));
	TSet volume = reinterpret_cast<TSet>(dll.Lookup(37));
	TTone single = reinterpret_cast<TTone>(dll.Lookup(36));
	TDual dual = reinterpret_cast<TDual>(dll.Lookup(9));
	TLengths lengths = reinterpret_cast<TLengths>(dll.Lookup(12));
	TRepeats repeats = reinterpret_cast<TRepeats>(dll.Lookup(13));
	TSequence sequence = reinterpret_cast<TSequence>(dll.Lookup(21));
	TDigits digits = reinterpret_cast<TDigits>(dll.Lookup(16));
	TStop stop = reinterpret_cast<TStop>(dll.Lookup(28));
	if (!stop || !create || !init || !volume || !single || !dual || !lengths || !digits || !sequence || !repeats)
		User::Leave(KErrNotSupported);

	TToneObserver observer;
	CBase* device = create();
	CleanupStack::PushL(device);
	init(device, observer, 2);
	CActiveScheduler::Start();
	User::LeaveIfError(observer.iError);
	TInt period;
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &period, NULL));
	volume(device, 7);
	for (TInt i = 0; i < 7; ++i) {
		TUint32 start = User::NTickCount();
		RDebug::Print(_L("Tone start %d tick %u"), i, start);
		if (!i) {
			single(device, 1000, TTimeIntervalMicroSeconds(500000));
		} else if (i == 1) {
			dual(device, 1400, 1800, TTimeIntervalMicroSeconds(400000));
		} else if (i == 2) {
			TInt on = 200000;
			TInt off = 100000;
			TInt pause = 300000;
			lengths(device, on, off, pause);
			digits(device, _L("15#"));
		} else if (i == 3 || i == 5) {
			_LIT8(KNote, "\x00\x11\x0a\x6c\x19\x0b");
			repeats(device, 1, TTimeIntervalMicroSeconds(i == 3 ? 150000 : 175000));
			sequence(device, KNote);
		} else if (i == 6) {
			repeats(device, 0, TTimeIntervalMicroSeconds(0));
			dual(device, 800, 1600, TTimeIntervalMicroSeconds(65200000));
		} else {
			repeats(device, -1, TTimeIntervalMicroSeconds(700000));
			single(device, 1200, TTimeIntervalMicroSeconds(200000));
			User::After(1780000);
			stop(device);
			continue;
		}
		CActiveScheduler::Start();
		User::LeaveIfError(observer.iError);
		TUint32 elapsed = (User::NTickCount() - start) * period / 1000;
		RDebug::Print(_L("Tone %d elapsed %u ms"), i, elapsed);
		if (i == 5 && elapsed < 675)
			User::Leave(KErrCorrupt);
	}

	typedef void (*TInitPcm)(CBase*, TObserver&, TInt);
	typedef void (*TConfigure)(CBase*, const TFormat&);
	TInitPcm initPcm = reinterpret_cast<TInitPcm>(dll.Lookup(6));
	TConfigure configure = reinterpret_cast<TConfigure>(dll.Lookup(3));
	TCommand play = reinterpret_cast<TCommand>(dll.Lookup(35));
	TObserver music = TObserver();
	music.iSubmit = reinterpret_cast<TCommand>(dll.Lookup(33));
	if (!configure || !play || !music.iSubmit)
		User::Leave(KErrNotSupported);
	CPeriodic* timer = CPeriodic::NewL(CActive::EPriorityStandard);
	CleanupStack::PushL(timer);
	music.iDevice = create();
	CleanupStack::PushL(music.iDevice);
	initPcm(music.iDevice, music, 1);
	CActiveScheduler::Start();
	User::LeaveIfError(music.iError);
	TFormat stereo = { 64, 2, 2, 4096 };
	configure(music.iDevice, stereo);
	music.iRate = 48000;
	music.iRemaining = 48000 * 10;
	music.iFrequency = 500;
	music.iPhase[0] = music.iPhase[1] = 0;
	volume(music.iDevice, 10);
	play(music.iDevice);
	RunFor(*timer, 4500000);
	for (TInt i = 0; i < 2; ++i) {
		volume(device, 5);
		observer.iError = KErrTimedOut;
		single(device, i ? 5000 : 1000, TTimeIntervalMicroSeconds(2000000));
		RunFor(*timer, 500000);
		volume(device, 10);
		RunFor(*timer, 500000);
		volume(device, 0);
		RunFor(*timer, 500000);
		volume(device, 5);
		RunFor(*timer, 1000000);
		User::LeaveIfError(observer.iError);
		RunFor(*timer, 300000);
	}
	User::LeaveIfError(music.iError);
	stop(music.iDevice);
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
	RDebug::Print(_L("DevTone regression result %d"), r);
	return r;
}
