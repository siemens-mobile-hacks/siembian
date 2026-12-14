#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>

static TDynamicDfcQue* TheQueue;
static TDfc* TheReady;
static NTimer ThePause;
static TUint16 ThePcm[KDspPcmWords];
static TUint16 TheReference[KDspPcmWords];
static TInt TheBlock;
static TInt TheTrial;
const TInt KAudioBlocks = 36;
const TInt KDrainBlocks = 12;

enum TFilter { EBypass, ESoftware, EDsp };

struct TTrial {
	TInt iRate;
	TInt iPeerRate;
	TFilter iFilter;
};

static const TTrial KTrials[] = {
	{ 48000, 0, EBypass }, { 44100, 0, EBypass }, { 48000, 0, EBypass },
	{ 48000, 48000, EBypass }, { 44100, 22050, EBypass }, { 48000, 48000, EBypass },
	{ 48000, 0, ESoftware }, { 44100, 0, ESoftware }, { 48000, 0, EBypass },
	{ 48000, 0, EDsp }, { 44100, 0, EDsp }, { 48000, 0, EBypass }
};

static void Start(TAny*);

static void NextTrial(TInt aResult) {
	if (aResult == KErrNone) {
		++TheTrial;
		TheReady->SetFunction(Start);
		aResult = ThePause.OneShot(NKern::TimerTicks(120), *TheReady);
		if (aResult == KErrNone)
			return;
	}
	Kern::Printf("PCM drain regression result %d", aResult);
}

static void ClosePeer(TAny*) {
	NextTrial(Pmb8876Dsp::ClosePlayback(1));
}

static void Send(TAny*) {
	TBool peer = KTrials[TheTrial].iPeerRate != 0;
	TInt drain = peer ? 2 : KDrainBlocks;
	TInt r;
	if (TheBlock < KAudioBlocks + drain) {
		const TUint16* pcm = ThePcm;
		TInt words = TheBlock < KAudioBlocks ? KDspPcmWords : 0;
		if (KTrials[TheTrial].iFilter == ESoftware && TheBlock <= KAudioBlocks) {
			for (TInt side = 0; side < 2; ++side) {
				TInt previous = TheBlock ? TInt16(TheReference[KDspPcmWords - 2 + side]) : 0;
				for (TInt i = side; i < KDspPcmWords; i += 2) {
					TInt sample = words ? TInt16(ThePcm[i]) : 0;
					previous = (2 * sample + 3 * previous + 2) >> 2;
					TheReference[i] = previous;
				}
			}
			pcm = TheReference;
			words = KDspPcmWords;
		}
		r = Pmb8876Dsp::WritePlayback(0, pcm, words);
		if (r == KErrNone) {
			++TheBlock;
			Pmb8876Dsp::NotifyPlayback(0, TheReady);
			return;
		}
		Pmb8876Dsp::ClosePlayback(0);
	} else {
		r = Pmb8876Dsp::ClosePlayback(0);
		if (peer && r == KErrNone) {
			TheReady->SetFunction(ClosePeer);
			r = ThePause.OneShot(NKern::TimerTicks(120), *TheReady);
			if (r == KErrNone)
				return;
		}
	}
	if (peer)
		Pmb8876Dsp::ClosePlayback(1);
	NextTrial(r);
}

static void Opened(TInt aResult) {
	if (aResult == KErrNone && KTrials[TheTrial].iFilter == EDsp) {
		static const TInt16 KLowPass[3][6] = {
			{ 0x2000, 0, -0x3000, 0, 0, 0x4000 },
			{ 0x2000, 0, 0, 0, 0, 0x7fff },
			{ 0x2000, 0, 0, 0, 0, 0x7fff }
		};
		aResult = Pmb8876Dsp::SetPlaybackFilter(&KLowPass, EFalse);
		if (aResult != KErrNone)
			Pmb8876Dsp::ClosePlayback(0);
	}
	TInt peerRate = KTrials[TheTrial].iPeerRate;
	if (aResult == KErrNone && peerRate) {
		aResult = Pmb8876Dsp::OpenPlayback(1, peerRate);
		if (aResult == KErrNone) {
			aResult = Pmb8876Dsp::WritePlayback(1, NULL, 0);
			if (aResult != KErrNone)
				Pmb8876Dsp::ClosePlayback(1);
		}
		if (aResult != KErrNone)
			Pmb8876Dsp::ClosePlayback(0);
	}
	if (aResult != KErrNone) {
		Kern::Printf("PCM drain regression result %d", aResult);
		return;
	}
	TheReady->SetFunction(Send);
	TheReady->Enque();
}

static void Start(TAny*) {
	if (TheTrial == sizeof(KTrials) / sizeof(KTrials[0])) {
		Kern::Printf("PCM drain regression result 0");
		return;
	}
	TheBlock = 0;
	TInt r = Pmb8876Dsp::OpenPlayback(0, KTrials[TheTrial].iRate);
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	static const TInt16 KWave[] = {
		0, 1266, 2408, 3314, 3896, 4096, 3896, 3314, 2408, 1266,
		0, -1266, -2408, -3314, -3896, -4096, -3896, -3314, -2408, -1266
	};
	for (TInt i = 0; i < KDspPcmWords / 2; ++i) {
		ThePcm[2 * i] = KWave[i % 20];
		ThePcm[2 * i + 1] = KWave[2 * i % 20];
	}
	_LIT(KName, "Drain");
	TInt r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::SetPlaybackVolume(10, 0);
	if (r != KErrNone)
		return r;
	TheReady = new TDfc(Start, NULL, TheQueue, 1);
	if (!TheReady)
		return KErrNoMemory;
	TheReady->Enque();
	return KErrNone;
}
