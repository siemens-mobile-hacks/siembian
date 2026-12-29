#include "engine.h"

static const TInt KFlat[KEqualizerBands] = {
	KEqualizerUnityQ12, KEqualizerUnityQ12, KEqualizerUnityQ12, KEqualizerUnityQ12, KEqualizerUnityQ12
};

TBool TSpeakerEffects::AreGainsValid(const TInt (&aGainsQ12)[KEqualizerBands]) {
	for (TInt i = 0; i < KEqualizerBands; ++i) {
		if (aGainsQ12[i] < KEqualizerMinQ12 || aGainsQ12[i] > KEqualizerMaxQ12)
			return EFalse;
	}
	return ETrue;
}

void TSpeakerEffects::Reset() {
	iEqualizer.Reset();
	iDspActive = EFalse;
	iSoftwareHistory = EFalse;
	iSoftwareOnly = EFalse;
}

TInt TSpeakerEffects::RestartEqualizer(TEqualizerBank aBank) {
	if (iDspActive) {
		TInt r = Audio::SetPlaybackEqualizer(KFlat, aBank);
		if (r != KErrNone)
			return r;
		iDspActive = EFalse;
	}
	iEqualizer.Reset();
	iSoftwareHistory = EFalse;
	return KErrNone;
}

TInt TSpeakerEffects::Filter(TUint16* aBuffer, TInt aWords, TBool aRate44, TEqualizerBank aBank, TBool aCanUseDsp) {
	TInt gains[KEqualizerBands];
	iEqualizer.GetGains(gains);
	TBool enabled = EFalse;
	TBool changed = EFalse;
	for (TInt i = 0; i < KEqualizerBands; ++i) {
		if (gains[i] != KEqualizerUnityQ12)
			enabled = ETrue;
		if (gains[i] != iDspGains[i])
			changed = ETrue;
	}
	if (!enabled)
		iSoftwareHistory = EFalse;
	if (!enabled && !iDspActive)
		return KErrNone;

	TBool useDsp = enabled && aCanUseDsp && !iSoftwareOnly;
	if (useDsp && iDspActive && !changed)
		return KErrNone;
	if (useDsp || iDspActive) {
		TEqualizerHistory history;
		if (enabled && !useDsp) {
			TInt r = Audio::ReadEqHistory(history);
			if (r != KErrNone)
				return r;
			iEqualizer.LoadHistory(history.iPass, history.iLow);
		}
		TInt r = Audio::SetPlaybackEqualizer(useDsp ? gains : KFlat, aBank);
		if (r == KErrNotSupported && !iDspActive) {
			iSoftwareOnly = ETrue;
		} else {
			if (r != KErrNone)
				return r;
			if (useDsp && iSoftwareHistory) {
				iEqualizer.SaveHistory(history.iPass, history.iLow);
				r = Audio::WriteEqHistory(history);
				if (r != KErrNone)
					return r;
				iSoftwareHistory = EFalse;
			}
			iDspActive = useDsp;
			if (useDsp) {
				memcpy(iDspGains, gains, sizeof(gains));
				return KErrNone;
			}
		}
	}
	iSoftwareHistory = enabled;
	iEqualizer.Process(aBuffer, aWords, aRate44, aBank == EEqualizer100Hz);
	return KErrNone;
}
