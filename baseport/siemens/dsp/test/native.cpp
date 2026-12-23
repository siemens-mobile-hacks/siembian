#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include "audio_player.h"
#include "../sound_hal.h"

static CAudioPlayer* OpenLC(TNewPlayer aNew, const TDesC& aFile, TAudioObserver& aObserver, TInt aPriority) {
	CAudioPlayer* player = aNew(aFile, aObserver, aPriority, 0, NULL);
	CleanupStack::PushL(player);
	while (!aObserver.iInitialized)
		CActiveScheduler::Start();
	User::LeaveIfError(aObserver.iError);
	if (aObserver.iDuration <= 0)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(player->SetVolume(player->MaxVolume() * 7 / 10));
	return player;
}

static void CheckRateL(TInt aExpected) {
	TInt rate = UserSvr::HalFunction(EHalGroupSound, KSoundHalSpeakerRateHz, NULL, NULL);
	if (rate != aExpected) {
		RDebug::Print(_L("Expected %d Hz, got %d Hz"), aExpected, rate);
		User::Leave(KErrCorrupt);
	}
}

static void WaitL(TAudioObserver& aObserver) {
	while (!aObserver.iPlayed)
		CActiveScheduler::Start();
	User::LeaveIfError(aObserver.iError);
}

typedef TInt (*TPosition)(CAudioPlayer*, TTimeIntervalMicroSeconds&);

static void CheckPositionL(TPosition aGet, CAudioPlayer* aPlayer, TInt aExpectedUs) {
	TTimeIntervalMicroSeconds position;
	User::LeaveIfError(aGet(aPlayer, position));
	TInt64 us = position.Int64();
	if (us < aExpectedUs - 300000 || us > aExpectedUs + 300000) {
		RDebug::Print(_L("Expected position near %d us, got %d"), aExpectedUs, TInt(us));
		User::Leave(KErrCorrupt);
	}
}

class CMetadataEntry : public CBase {
public:
	HBufC* iName;
	HBufC* iValue;
};

class MDrmCommands {
public:
	virtual TInt DisableAutomaticIntent(TBool aDisable) = 0;
	virtual TInt ExecuteIntent(TInt aIntent) = 0;
	virtual TInt EvaluateIntent(TInt aIntent) = 0;
};

static void CheckFileL(RLibrary& aLibrary, CAudioPlayer* aPlayer) {
	typedef TInt (*TCount)(CAudioPlayer*, TInt&);
	typedef CMetadataEntry* (*TEntry)(CAudioPlayer*, TInt);
	typedef MDrmCommands* (*TDrm)(CAudioPlayer*);
	TCount count = reinterpret_cast<TCount>(aLibrary.Lookup(30));
	TEntry entry = reinterpret_cast<TEntry>(aLibrary.Lookup(24));
	TDrm drm = reinterpret_cast<TDrm>(aLibrary.Lookup(27));
	if (!count || !entry || !drm)
		User::Leave(KErrNotSupported);

	TInt entries = 0;
	TInt result = count(aPlayer, entries);
	RDebug::Print(_L("Metadata %d entries %d"), result, entries);
	User::LeaveIfError(result);
	TBool title = EFalse;
	for (TInt i = 0; i < entries; ++i) {
		CMetadataEntry* item = entry(aPlayer, i);
		RDebug::Print(_L("Tag %S %S"), item->iName, item->iValue);
		if (item->iName->CompareF(_L("title")) == 0 && *item->iValue == _L("Simba 44100"))
			title = ETrue;
		delete item;
	}
	MDrmCommands* rights = drm(aPlayer);
	const TInt KPlay = 1;
	TInt intent = rights ? rights->EvaluateIntent(KPlay) : KErrNotSupported;
	RDebug::Print(_L("Evaluate play %d"), intent);
	User::LeaveIfError(intent);
	if (!title)
		User::Leave(KErrCorrupt);
}

static void CheckPresetsL(TNewPlayer aNew) {
	TAudioObserver music = TAudioObserver();
	CAudioPlayer* track = OpenLC(aNew, _L("z:\\resource\\presets.mp3"), music, 0);
	RLibrary library;
	User::LeaveIfError(library.Load(_L("AudioEqualizerUtility.dll")));
	CleanupClosePushL(library);
	typedef CBase* (*TFactory)(CAudioPlayer*);
	typedef void (*TApply)(CBase*, TInt);
	TFactory create = reinterpret_cast<TFactory>(library.Lookup(16));
	TApply apply = reinterpret_cast<TApply>(library.Lookup(4));
	if (!create || !apply)
		User::Leave(KErrNotSupported);

	CBase* utility = create(track);
	CleanupStack::PushL(utility);
	track->Play();
	User::After(900000);
	for (TInt preset = 0; preset < 6; ++preset) {
		apply(utility, preset);
		User::After(800000);
	}
	TRAPD(result, apply(utility, 6));
	if (result != KErrArgument)
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(utility);
	WaitL(music);
	CleanupStack::PopAndDestroy(&library);
	CleanupStack::PopAndDestroy(track);
}

static void CheckL() {
	RLibrary dll;
	User::LeaveIfError(dll.Load(_L("MediaClientAudio.dll")));
	CleanupClosePushL(dll);
	TNewPlayer create = reinterpret_cast<TNewPlayer>(dll.Lookup(19));
	TPosition position = reinterpret_cast<TPosition>(dll.Lookup(14));
	if (!create || !position)
		User::Leave(KErrNotSupported);

	const TInt KErrCANoRights = -17452;
	TAudioObserver denied = TAudioObserver();
	TRAPD(error,
		OpenLC(create, _L("z:\\resource\\peer.dcf"), denied, 0);
		CleanupStack::PopAndDestroy();
	);
	RDebug::Print(_L("Restricted MP3 open %d"), error);
	if (error != KErrCANoRights)
		User::Leave(KErrCorrupt);
	CheckRateL(0);

	_LIT(KMusic, "z:\\resource\\tone.mp3");
	TAudioObserver music = TAudioObserver();
	TAudioObserver midi = TAudioObserver();
	CAudioPlayer* track = OpenLC(create, KMusic, music, 0);
	CheckFileL(dll, track);
	CAudioPlayer* note = OpenLC(create, _L("z:\\resource\\simbatest.mid"), midi, 10);
	track->Play();
	User::After(1500000);
	CheckRateL(44100);
	CheckPositionL(position, track, 1500000);
	note->Play();
	WaitL(midi);
	CleanupStack::PopAndDestroy(note);
	CheckRateL(44100);
	for (TInt i = 0; i < 2; ++i) {
		TAudioObserver alert = TAudioObserver();
		CAudioPlayer* wav = OpenLC(create, i ? _L("z:\\resource\\alert.wav") : _L("z:\\resource\\voice.wav"), alert, 10);
		wav->Play();
		WaitL(alert);
		CleanupStack::PopAndDestroy(wav);
		CheckRateL(44100);
	}
	WaitL(music);
	CleanupStack::PopAndDestroy(track);
	User::After(500000);
	CheckRateL(0);

	TAudioObserver first = TAudioObserver();
	TAudioObserver second = TAudioObserver();
	CAudioPlayer* song = OpenLC(create, _L("z:\\resource\\long.mid"), first, 0);
	track = OpenLC(create, KMusic, second, 10);
	song->Play();
	User::After(1500000);
	CheckRateL(48000);
	track->Play();
	User::After(1200000);
	CheckRateL(48000);
	CheckPositionL(position, track, 1200000);
	WaitL(first);
	WaitL(second);
	CleanupStack::PopAndDestroy(2);
	User::After(500000);
	CheckRateL(0);

	_LIT(KHigh, "z:\\resource\\high.mp3");
	TAudioObserver high = TAudioObserver();
	track = OpenLC(create, KHigh, high, 0);
	track->Play();
	User::After(1000000);
	CheckRateL(48000);
	CheckPositionL(position, track, 1000000);
	WaitL(high);
	CleanupStack::PopAndDestroy(track);
	User::After(500000);
	CheckRateL(0);

	TAudioObserver replay = TAudioObserver();
	_LIT(KPeer, "z:\\resource\\peer.mp3");
	TAudioObserver peer = TAudioObserver();
	track = OpenLC(create, KMusic, replay, 0);
	CAudioPlayer* overlay = OpenLC(create, KPeer, peer, 10);
	track->Play();
	User::After(1500000);
	CheckRateL(44100);
	overlay->Play();
	WaitL(peer);
	CheckRateL(44100);
	CleanupStack::PopAndDestroy(overlay);
	TAudioObserver mixed = TAudioObserver();
	overlay = OpenLC(create, KHigh, mixed, 10);
	overlay->Play();
	WaitL(mixed);
	CheckRateL(44100);
	WaitL(replay);
	CleanupStack::PopAndDestroy(2);
	User::After(500000);
	CheckRateL(0);

	TAudioObserver reverse = TAudioObserver();
	TAudioObserver native = TAudioObserver();
	track = OpenLC(create, KHigh, reverse, 0);
	overlay = OpenLC(create, KPeer, native, 10);
	track->Play();
	User::After(400000);
	CheckRateL(48000);
	overlay->Play();
	WaitL(native);
	CheckRateL(48000);
	WaitL(reverse);
	CleanupStack::PopAndDestroy(2);
	User::After(500000);
	CheckRateL(0);
	CheckPresetsL(create);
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
	RDebug::Print(_L("Native audio regression result %d"), r);
	return r;
}
