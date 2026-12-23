#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>

#include "rate_change.h"

static TPcmRateChange TheRateChange;
static TDynamicDfcQue* TheQueue;
static TDfc* TheReady;
static TDfc* TheVoice;
static TUint16 TheLeft[KDspPcmWords];
static TUint16 TheRight[KDspPcmWords];
static TInt TheBlock;
static TInt TheRate = 44100;
static TUint32 TheStartUs;
static TInt TheDurationUs;

static const TInt KVoiceBlocks = 100;
static const TInt KDrainBlocks = 2;
static const TInt KSwitchBlock = KVoiceBlocks + KDrainBlocks;
static const TInt KTotalBlocks[] = { 3 * KVoiceBlocks + 45, KSwitchBlock + 45 };
static TInt TheBlocks[2];
static TUint32 TheFirstUs[2];
static TInt TheElapsedUs[2];

static void Start(TAny*);

static TInt CheckMaskedPair() {
	const TUint pair = (1 << 8) | (1 << 7);
	for (TInt attempt = 0; attempt < 3; ++attempt) {
		TInt r = Pmb8876Dsp::PreparePlayback(0, NULL, 0);
		if (r == KErrNone)
			r = Pmb8876Dsp::PreparePlayback(1, NULL, 0);
		if (r != KErrNone)
			return r;

		SCU_DSP_SRC(1) = MOD_SRC_CLRR | MOD_SRC_SRE;
		r = Pmb8876Dsp::PublishPlayback(0);
		if (r == KErrNone)
			r = Pmb8876Dsp::PublishPlayback(1);
		if (r != KErrNone)
			return r;

		Pmb8876Dsp::NotifyPlayback(0, TheReady);
		Pmb8876Dsp::NotifyPlayback(1, TheVoice);
		if ((DSP_COM_STATUS & pair) == pair) {
			NKern::Sleep(NKern::TimerTicks(40));
			if (!(SCU_DSP_SRC(1) & MOD_SRC_SRR) || (DSP_COM_STATUS & pair) ||
				TheReady->Queued() || TheVoice->Queued())
				return KErrNotReady;
			return KErrNone;
		}

		Pmb8876Dsp::NotifyPlayback(0, NULL);
		Pmb8876Dsp::NotifyPlayback(1, NULL);
		TheReady->Cancel();
		TheVoice->Cancel();
		NKern::Sleep(NKern::TimerTicks(10));
	}
	return KErrTimedOut;
}

static TInt CheckPairedIrq() {
	TInt r = Interrupt::Disable(VIC_SCU_DSP1_IRQ);
	if (r != KErrNone)
		return r;
	NKern::Sleep(NKern::TimerTicks(40));
	r = CheckMaskedPair();
	TInt restore = Interrupt::Enable(VIC_SCU_DSP1_IRQ);
	if (r != KErrNone || restore != KErrNone)
		return r == KErrNone ? restore : r;
	NKern::Sleep(NKern::TimerTicks(15));
	return TheReady->Queued() && TheVoice->Queued() ? KErrNone : KErrNotReady;
}

static void SendVoice(TAny* aBuffer) {
	TUint16* samples = static_cast<TUint16*>(aBuffer);
	TUint i = samples == TheRight ? 1 : 0;
	TDfc* ready = i ? TheVoice : TheReady;
	TInt count = TheBlocks[i];
	TInt step = i ? 1 : 3;
	TInt r = KErrNone;
	if (!Pmb8876Dsp::PlaybackReady(i)) {
		r = KErrNotReady;
	} else {
		if (count == step * 5)
			TheFirstUs[i] = STM_TIM0;
		if (count == step * 95)
			TheElapsedUs[i] = STM_TIM0 - TheFirstUs[i];
		if (i && (count == 20 || count == 40))
			r = Pmb8876Dsp::SetPlaybackGain(1, count == 20 ? 16384 : 32768);
		if (i && (count == 55 || count == 75))
			r = Pmb8876Dsp::SetPlaybackGain(0, count == 55 ? 16384 : 32768);
		if (i && count == KSwitchBlock) {
			r = TheRateChange.Reopen(48000, *ready);
			if (r == KRequestPending)
				return;
		}
		TInt words = KDspPcmWords;
		// Flush the 220-frame lookahead in job 61 before removing group 5.
		if (i && count < KSwitchBlock)
			words = count < KVoiceBlocks ? KDspPcmWords / 2 : 0;
		if (r == KErrNone)
			r = Pmb8876Dsp::WritePlayback(i, samples, words);
		if (r == KErrNone)
			++TheBlocks[i];
	}
	if (r == KErrNone) {
		if (TheBlocks[i] < KTotalBlocks[i])
			Pmb8876Dsp::NotifyPlayback(i, ready);
		if (TheBlocks[0] < KTotalBlocks[0] || TheBlocks[1] < KTotalBlocks[1])
			return;
		r = CheckPairedIrq();
	}
	TheRateChange.Cancel();
	TInt closeB = Pmb8876Dsp::ClosePlayback(1);
	TInt closeA = Pmb8876Dsp::ClosePlayback(0);
	TheReady->Cancel();
	TheVoice->Cancel();
	Kern::Printf("PCM paired 48/8 kHz 1800 ms in %d and %d us", TheElapsedUs[0], TheElapsedUs[1]);
	if (r == KErrNone)
		r = closeB == KErrNone ? closeA : closeB;
	for (TInt i = 0; i < 2; ++i) {
		if (r == KErrNone && (TheElapsedUs[i] < 1780000 || TheElapsedUs[i] > 1820000))
			r = KErrTimedOut;
	}
	Kern::Printf("PCM rate regression result %d", r);
}

static TInt OpenSecondary() {
	const TInt rates[] = { 8000, 16000, 22050, 24000, 32000, 44100, 48000 };
	for (TUint i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i) {
		TInt rate = rates[i];
		if (TheRate == 44100 ? rate == 22050 : rate == 8000 || rate == 48000)
			continue;
		TInt result = Pmb8876Dsp::OpenPlayback(1, rate);
		if (result != KErrInUse) {
			Kern::Printf("Unexpected PCM1 admission at %d over %d Hz: %d", rate, TheRate, result);
			if (result == KErrNone)
				Pmb8876Dsp::ClosePlayback(1);
			return KErrCorrupt;
		}
	}
	return Pmb8876Dsp::OpenPlayback(1, TheRate == 44100 ? 22050 : 48000);
}

static TInt CloseChannel(TUint aChannel) {
	TInt r = Pmb8876Dsp::ClosePlayback(aChannel);
	if (r != KErrNone)
		return r;
	Pmb8876Dsp::NotifyPlayback(aChannel, TheVoice);
	TBool queued = TheVoice->Queued();
	Pmb8876Dsp::NotifyPlayback(aChannel, NULL);
	TheVoice->Cancel();
	if (queued || Pmb8876Dsp::PlaybackReady(aChannel))
		return KErrCorrupt;
	return KErrNone;
}

static void Send(TAny*) {
	TBool left = TheBlock < 210 || TheBlock >= 255;
	TBool right = TheBlock >= 45 && TheBlock < 300;
	if (((TheBlock > 45 && TheBlock < 210) || TheBlock == 300) && !Pmb8876Dsp::PlaybackReady(1)) {
		Pmb8876Dsp::NotifyPlayback(1, TheReady);
		return;
	}
	if ((TheBlock == 210 || (TheBlock > 255 && TheBlock < 300)) && !Pmb8876Dsp::PlaybackReady(0)) {
		Pmb8876Dsp::NotifyPlayback(0, TheReady);
		return;
	}
	TInt r = KErrNone;
	if (TheBlock == 45) {
		r = OpenSecondary();
		if (TheRate == 44100 && r == KErrNone && Pmb8876Dsp::WritePlayback(1, TheLeft, KDspPcmWords) != KErrArgument)
			r = KErrCorrupt;
		if (r == KErrNone && (Pmb8876Dsp::OpenPlayback(0, TheRate) != KErrInUse ||
			Pmb8876Dsp::OpenPlayback(1, 48000) != KErrInUse ||
			Pmb8876Dsp::OpenPlayback(2, 48000) != KErrArgument))
			r = KErrCorrupt;
		TheStartUs = STM_TIM0;
	} else if (TheBlock == 60) {
		r = Pmb8876Dsp::SetTone(1000, 0, 0);
	} else if (TheBlock == 95) {
		r = Pmb8876Dsp::SetTone(0, 0, 0);
	} else if (TheBlock == 100) {
		r = Pmb8876Dsp::SetPlaybackGain(1, 16384);
	} else if (TheBlock == 150) {
		r = Pmb8876Dsp::SetPlaybackGain(1, 32768);
		if (r == KErrNone)
			r = Pmb8876Dsp::SetPlaybackGain(0, 16384);
	} else if (TheBlock == 195) {
		TheDurationUs = STM_TIM0 - TheStartUs;
		TInt ms = 48000000 / TheRate;
		if (TheDurationUs < (ms - 20) * 1000 || TheDurationUs > (ms + 20) * 1000)
			r = KErrTimedOut;
	} else if (TheBlock == 205) {
		r = Pmb8876Dsp::SetPlaybackGain(0, 32768);
	} else if (TheBlock == 210) {
		r = Pmb8876Dsp::PreparePlayback(0, TheLeft, KDspPcmWords);
		const volatile TUint16* pcm = reinterpret_cast<const volatile TUint16*>(DSP_RAM_BASE) + 0x6db;
		for (TInt i = 0; r == KErrNone && i < KDspPcmWords; ++i) {
			if (pcm[i] != TheLeft[i])
				r = KErrCorrupt;
		}
		if (r == KErrNone && (DSP_COM_STATUS & (1 << 8)))
			r = KErrCorrupt;
		if (r == KErrNone && Pmb8876Dsp::WritePlayback(0, TheRight, KDspPcmWords) != KErrInUse)
			r = KErrCorrupt;
		if (r == KErrNone)
			r = CloseChannel(0);
	} else if (TheBlock == 255) {
		r = Pmb8876Dsp::OpenPlayback(0, TheRate);
		if (r == KErrNone && Pmb8876Dsp::PublishPlayback(0) != KErrNotReady)
			r = KErrCorrupt;
	} else if (TheBlock == 300) {
		Pmb8876Dsp::NotifyPlayback(1, TheReady);
		TBool queued = TheReady->Queued();
		r = CloseChannel(1);
		TheReady->Cancel();
		if (!queued)
			r = KErrNotReady;
	}
	if (r == KErrNone && TheBlock < 345) {
		if (left)
			r = Pmb8876Dsp::WritePlayback(0, TheLeft, KDspPcmWords);
		if (right && r == KErrNone) {
			TInt words = TheRate == 44100 ? KDspPcmWords / 2 : KDspPcmWords;
			r = Pmb8876Dsp::PreparePlayback(1, TheRight, words);
			if (TheBlock == 45) {
				const volatile TUint16* pcm = reinterpret_cast<const volatile TUint16*>(DSP_RAM_BASE) + 0x95b;
				for (TInt i = 0; r == KErrNone && i < words; ++i) {
					if (pcm[i] != TheRight[i])
						r = KErrCorrupt;
				}
			}
			if (r == KErrNone)
				r = Pmb8876Dsp::PublishPlayback(1);
		}
		if (r == KErrNone) {
			++TheBlock;
			Pmb8876Dsp::NotifyPlayback(TheBlock >= 210 && TheBlock < 300 ? 1 : 0, TheReady);
			return;
		}
	}
	if (r == KErrNone && TheRate == 48000) {
		r = Pmb8876Dsp::OpenPlayback(1, 8000);
		if (r == KErrNone) {
			TheReady->SetFunction(SendVoice);
			TheVoice->Enque();
			SendVoice(TheLeft);
			return;
		}
	}
	if (right)
		Pmb8876Dsp::ClosePlayback(1);
	TInt close = Pmb8876Dsp::ClosePlayback(0);
	Kern::Printf("PCM paired %d Hz 150 blocks in %d us", TheRate, TheDurationUs);
	if (r == KErrNone && close == KErrNone && TheRate == 44100) {
		TheRate = 48000;
		TheBlock = 0;
		Start(NULL);
	} else {
		Kern::Printf("PCM rate regression result %d", r == KErrNone ? close : r);
	}
}

static void Opened(TInt aResult) {
	if (aResult != KErrNone) {
		Kern::Printf("PCM rate regression result %d", aResult);
		return;
	}
	TheReady->SetFunction(Send);
	TheReady->Enque();
}

static void Start(TAny*) {
	static const TInt16 KWave[] = {
		0, 1266, 2408, 3314, 3896, 4096, 3896, 3314, 2408, 1266,
		0, -1266, -2408, -3314, -3896, -4096, -3896, -3314, -2408, -1266
	};
	TBool e71 = static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid == KHwidE71;
	TInt leftScale = e71 ? 32 : 1;
	TInt rightScale = e71 ? 4 : 1;
	for (TInt i = 0; i < KDspPcmWords / 2; ++i) {
		TheLeft[2 * i] = KWave[i % 20] * leftScale / 8;
		TheRight[2 * i + 1] = KWave[(TheRate == 44100 ? i : 2 * i) % 20] * rightScale / 8;
	}
	TInt r = Pmb8876Dsp::SetPlaybackVolume(e71 ? 15 : 10, 0);
	if (r == KErrNone && e71 && TheRate == 44100) {
		r = Pmb8876Dsp::OpenPlayback(0, TheRate);
		if (r == KRequestPending) {
			r = CloseChannel(0);
		} else if (r == KErrNone) {
			Pmb8876Dsp::ClosePlayback(0);
			r = KErrCorrupt;
		}
	}
	if (r == KErrNone)
		r = Pmb8876Dsp::OpenPlayback(0, TheRate);
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	_LIT(KName, "Rates");
	TInt r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	TheReady = new TDfc(Start, TheLeft, TheQueue, 1);
	if (!TheReady)
		return KErrNoMemory;
	TheVoice = new TDfc(SendVoice, TheRight, TheQueue, 1);
	if (!TheVoice) {
		delete TheReady;
		return KErrNoMemory;
	}
	TheReady->Enque();
	return KErrNone;
}
