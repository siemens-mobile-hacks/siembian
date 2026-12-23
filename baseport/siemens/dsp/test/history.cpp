#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "../../../drivers/isi/equalizer.h"

static TDynamicDfcQue* TheQueue;
static TDfc* TheReady;
static NTimer TheRetry;
static TInt TheRetries;
static TMdaifEqualizer TheSoftware;
static TUint16 ThePcm[KDspPcmWords];

struct THistoryTrial {
	TInt iRate;
	TDspEqualizerBank iBank;
};

static const THistoryTrial KTrials[] = {
	{ 48000, EDspEq100Hz }, { 44100, EDspEq100Hz },
	{ 48000, EDspEq60Hz }, { 44100, EDspEq60Hz }
};
static TUint TheTrial;

static void Start();

static void Finish(TInt aResult) {
	TInt close = Pmb8876Dsp::ClosePlayback();
	if (aResult == KErrNone)
		aResult = close;
	if (aResult == KErrNone && ++TheTrial < sizeof(KTrials) / sizeof(KTrials[0])) {
		Start();
		return;
	}
	Kern::Printf("History regression result %d", aResult);
}

static TInt CheckHistory(const TDspEqHistory& aExpected) {
	TDspEqHistory actual;
	TInt r = Pmb8876Dsp::ReadEqHistory(actual);
	if (r != KErrNone)
		return r;
	for (TInt i = 0; i < 10; ++i) {
		if (actual.iPass[i] != aExpected.iPass[i] || actual.iLow[i] != aExpected.iLow[i]) {
			Kern::Printf("History %d %x %x expected %x %x", i, actual.iPass[i], actual.iLow[i],
				aExpected.iPass[i], aExpected.iLow[i]);
			return KErrCorrupt;
		}
	}
	return KErrNone;
}

static void Check(TAny*) {
	TDspEqHistory expected;
	TheSoftware.SaveHistory(expected.iPass, expected.iLow);
	TInt r = CheckHistory(expected);
	if (r == KErrInUse && ++TheRetries < 5) {
		r = TheRetry.OneShot(1, *TheReady);
		if (r == KErrNone)
			return;
	}
	Finish(r);
}

static void Opened(TInt r) {
	const THistoryTrial& trial = KTrials[TheTrial];
	Kern::Printf("History %d Hz bank %d", trial.iRate, trial.iBank);
	TheSoftware.Reset();
	const TInt gains[5] = { 6144, 3072, 6144, 3072, 6144 };
	TheSoftware.SetGains(gains);
	if (r == KErrNone)
		r = Pmb8876Dsp::SetPlaybackEqualizer(gains, trial.iBank);
	TDspEqHistory initial;
	ThePcm[0] = 9000;
	ThePcm[1] = TUint16(-3000);
	TheSoftware.Process(ThePcm, 2, trial.iRate == 44100, trial.iBank == EDspEq100Hz);
	TheSoftware.SaveHistory(initial.iPass, initial.iLow);
	if (r == KErrNone)
		r = Pmb8876Dsp::WriteEqHistory(initial);
	if (r == KErrNone)
		r = CheckHistory(initial);
	for (TInt i = 0; i < KDspPcmWords; ++i)
		ThePcm[i] = (i * 73 % 3000) - 1500;
	if (r == KErrNone)
		r = Pmb8876Dsp::WritePlayback(ThePcm, KDspPcmWords);
	if (r != KErrNone) {
		Finish(r);
		return;
	}
	TheSoftware.Process(ThePcm, KDspPcmWords, trial.iRate == 44100, trial.iBank == EDspEq100Hz);
	Pmb8876Dsp::NotifyPlayback(0, TheReady);
}

static void Start() {
	TheRetries = 0;
	TInt r = Pmb8876Dsp::OpenPlayback(0, KTrials[TheTrial].iRate);
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = DspInit();
	if (r != KErrNone)
		return r;
	_LIT(KName, "History");
	r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	TheReady = new TDfc(Check, NULL, TheQueue, 1);
	if (!TheReady)
		return KErrNoMemory;
	Start();
	return KErrNone;
}
