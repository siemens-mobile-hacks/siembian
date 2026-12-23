#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>
#include <pasic.h>
#include "filter_script.h"

static TDfc* TheReady;
static TDynamicDfcQue* TheQueue;
static TUint16 ThePcm[KDspPcmWords];
static TInt TheBlock;
static TInt TheTrial;
const TInt KBlocks = 60;
static const TInt KRates[] = { 48000, 48000, 44100, 44100 };

static TInt ConfigureBypass(TInt aRate) {
	const TUint16 code[] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		21, 0, 0, 0, 0,
		0, 7 << 10,
		(EJTabReset << 9) | 1, 0x6021,
		(EJTabBank << 9) | 1, 1,
		(EDConfJTab << 9) | 2, 0x605b, TUint16(aRate),
		(EDConfJTab << 9) | 1, 0x6002,
		(EDConfJTab << 9) | 4, 0x6053, 1, 0, 0,
		(EDConfJTab << 9) | 1, 0x6002,
		(EDConfJTab << 9) | 2, 0x6006, 0
	};
	return RunFilterScript(code, sizeof(code) / sizeof(TUint16));
}

static void Start();

static void Send(TAny*) {
	TInt r = KErrNone;
	if (TheBlock < 6 * KBlocks) {
		TInt phase = TheBlock / KBlocks;
		TUint32 state = 17 + (TheBlock % KBlocks);
		for (TInt i = 0; i < KDspPcmWords; i += 2) {
			state = state * 1664525u + 1013904223u;
			TInt sample = TInt(state >> 18) - 8192;
			TInt left = 0;
			TInt right = 0;
			switch (phase) {
				case 0:
					if (TheBlock == 15 && !i)
						left = 24576;
					if (TheBlock == 40 && !i)
						right = 24576;
					break;
				case 1:
					left = sample;
					break;
				case 2:
					right = sample;
					break;
				case 3:
					left = right = sample;
					break;
				case 4:
					left = sample;
					right = -sample;
					break;
			}
			ThePcm[i] = left;
			ThePcm[i + 1] = right;
		}
		r = Pmb8876Dsp::WritePlayback(ThePcm, KDspPcmWords);
		if (r == KErrNone) {
			++TheBlock;
			Pmb8876Dsp::NotifyPlayback(0, TheReady);
			return;
		}
	}
	TInt close = Pmb8876Dsp::ClosePlayback();
	if (r == KErrNone)
		r = close;
	if (r == KErrNone && ++TheTrial < 4) {
		Start();
		return;
	}
	Kern::Printf("Spatial regression result %d", r);
}

static void Opened(TInt aResult) {
	TInt rate = KRates[TheTrial];
	if (aResult == KErrNone) {
		aResult = (TheTrial & 1) ? Pmb8876Dsp::SetStereoWidening(ETrue) : ConfigureBypass(rate);
		if (aResult != KErrNone)
			Pmb8876Dsp::ClosePlayback();
	}
	Kern::Printf("Spatial rate %d flag %d open %d", rate, TheTrial & 1, aResult);
	if (aResult != KErrNone) {
		Kern::Printf("Spatial regression result %d", aResult);
		return;
	}
	TheBlock = 0;
	Send(NULL);
}

static void Start() {
	TInt r = Pmb8876Dsp::OpenPlayback(0, KRates[TheTrial]);
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	if (static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid != KHwidE71)
		return KErrNotSupported;
	TInt r = DspInit();
	if (r != KErrNone)
		return r;
	_LIT(KName, "Spatial");
	r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	Pmb8876Dsp::SetMediaOutput(EDspStereoHeadset);
	r = Pmb8876Dsp::SetPlaybackVolume(12, 0);
	if (r != KErrNone)
		return r;
	TheReady = new TDfc(Send, NULL, TheQueue, 1);
	if (!TheReady)
		return KErrNoMemory;
	Start();
	return KErrNone;
}
