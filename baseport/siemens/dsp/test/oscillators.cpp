#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#ifdef NARROW_PULSES
#include "stereo_capture.h"
#endif

static TDynamicDfcQue* TheQueue;
static TDfc* TheNext;
static NTimer TheTimer;
static TInt TheStep;
static TInt TheRate;
static TInt TheBlock;
static TUint32 TheStartUs;
static TInt TheElapsedUs;
static TBool TheSquare;
static TUint16 ThePcm[KDspPcmWords];

static void Opened(TInt aResult);

static void OpenPcm(TInt aRate) {
	TheRate = aRate;
	TheBlock = 0;
	TInt r = Pmb8876Dsp::SetPlaybackVolume(15, 0);
	if (r == KErrNone)
		r = Pmb8876Dsp::OpenPlayback(0, TheRate);
	if (r != KRequestPending)
		Opened(r);
}

static void Send(TAny*) {
	static const TInt16 KWave[] = {
		0, 10126, 19260, 26509, 31163, 32767, 31163, 26509, 19260, 10126,
		0, -10126, -19260, -26509, -31163, -32767, -31163, -26509, -19260, -10126
	};
	TInt r = KErrNone;
	if (TheBlock == 15)
		TheStartUs = STM_TIM0;
	if (TheBlock == 165) {
		TheElapsedUs = STM_TIM0 - TheStartUs;
		TInt us = TInt(TInt64(48000) * 1000000 / TheRate);
		if (TheElapsedUs < us - 20000 || TheElapsedUs > us + 20000)
			r = KErrTimedOut;
	}
	static const struct TPulse {
		TInt iWidth;
		TInt iScale;
		TInt iHz;
		TInt iBlocks;
	} KPulses[] = {
		{ 16, 1, 0, 45 },
		{ 16, 1, 997, 45 },
		{ 16, 2, 997, 45 },
#ifdef NARROW_PULSES
		{ 1, 1, 2063, 45 },
		{ 1, 1, 0, 315 },
		{ 1, 1, 2063, 45 }
#endif
	};
	const TInt KPulseCount = sizeof(KPulses) / sizeof(KPulses[0]);
	TInt blocks = 180;
	if (TheSquare && TheRate == 48000) {
		for (TInt i = 0; i < KPulseCount; ++i)
			blocks += KPulses[i].iBlocks;
	}
	if (TheBlock >= 180) {
		TInt start = 180;
		for (TInt index = 0; index < KPulseCount; ++index) {
			const TPulse& pulse = KPulses[index];
			if (TheBlock != start) {
				start += pulse.iBlocks;
				continue;
			}
			for (TInt i = 0; i < KDspPcmWords; i += 2) {
				TBool high = (i / 2) % 64 < pulse.iWidth;
				ThePcm[i] = (high ? 32767 : -32768) / pulse.iScale;
				ThePcm[i + 1] = (high ? -32768 : 32767) / pulse.iScale;
			}
			r = Pmb8876Dsp::SetTone(pulse.iHz, pulse.iHz, pulse.iHz);
			break;
		}
	} else if (TheSquare) {
		TInt quarter = TheRate / 16;
		if (TheBlock == 0) {
			for (TInt i = 0; i < KDspPcmWords; i += 2) {
				ThePcm[i] = (i & 32) ? 32767 : -32768;
				ThePcm[i + 1] = (i & 32) ? -32768 : 32767;
			}
			r = Pmb8876Dsp::SetTone(quarter, 0, 0);
		} else if (TheBlock == 45) {
			r = Pmb8876Dsp::SetTone(quarter, quarter, quarter);
#ifndef AUDIO_CONTROL
		} else if (TheBlock == 90) {
			r = Pmb8876Dsp::SetTone(51, 51, 51);
		} else if (TheBlock == 135) {
			r = Pmb8876Dsp::SetTone(3999, 3999, 3999);
#endif
		}
	} else {
		if (TheBlock == 45) {
#ifdef AUDIO_CONTROL
			r = Pmb8876Dsp::SetTone(0, 0, 0);
#else
			r = Pmb8876Dsp::SetTone(697, 1209, 1633);
#endif
		}
		if (TheBlock == 135)
			r = Pmb8876Dsp::SetTone(0, 0, 0);
		if (TheBlock == 0 || TheBlock == 90) {
			for (TInt i = 0; i < KDspPcmWords; i += 2)
				ThePcm[i] = ThePcm[i + 1] = KWave[(i / 2) % 20] / (TheBlock ? 1 : 8);
		}
	}
	if (r == KErrNone && TheBlock < blocks) {
		r = Pmb8876Dsp::WritePlayback(ThePcm, KDspPcmWords);
		if (r == KErrNone) {
			++TheBlock;
			Pmb8876Dsp::NotifyPlayback(0, TheNext);
			return;
		}
	}
	TInt close = Pmb8876Dsp::ClosePlayback();
	Kern::Printf("PCM %d Hz 48000 frames in %d us", TheRate, TheElapsedUs);
	if (r == KErrNone)
		r = close;
	if (r == KErrNone && TheRate == 44100) {
		OpenPcm(48000);
	} else if (r == KErrNone && !TheSquare) {
		TheSquare = ETrue;
		OpenPcm(44100);
	} else {
		Kern::Printf("DSP oscillator regression result %d", r);
	}
}

static void Advance(TAny*) {
	static const TInt KNotes[][3] = {
		{ 697, 1209, 2600 },
		{ 0, 0, 2600 },
		{ 0, 0, 0 },
		{ 770, 2000, 1336 },
		{ 0, 0, 0 }
	};
	TInt r = KErrNone;
	if (TheStep < TInt(sizeof(KNotes) / sizeof(KNotes[0]))) {
		const TInt* note = KNotes[TheStep++];
		r = Pmb8876Dsp::SetTone(note[0], note[1], note[2]);
		if (r == KErrNone)
			r = TheTimer.OneShot(NKern::TimerTicks(300), *TheNext);
		if (r == KErrNone)
			return;
	}
	TInt close = Pmb8876Dsp::ClosePlayback();
	if (r == KErrNone && close == KErrNone)
		OpenPcm(44100);
	else
		Kern::Printf("DSP oscillator regression result %d", r == KErrNone ? close : r);
}

static void Opened(TInt aResult) {
#ifdef NARROW_PULSES
	if (aResult == KErrNone && TheRate) {
		aResult = EnableStereoCapture();
		if (aResult != KErrNone)
			Pmb8876Dsp::ClosePlayback();
	}
#endif
	if (aResult != KErrNone) {
		Kern::Printf("DSP oscillator regression result %d", aResult);
		return;
	}
	if (!TheRate && (Pmb8876Dsp::OpenPlayback(1, 48000) != KErrInUse ||
		Pmb8876Dsp::WritePlayback(NULL, 0) != KErrNotReady ||
		Pmb8876Dsp::SetTone(50, 0, 0) != KErrArgument ||
		Pmb8876Dsp::SetTone(0, 4000, 0) != KErrArgument)) {
		Pmb8876Dsp::ClosePlayback();
		Kern::Printf("DSP oscillator regression result 2");
		return;
	}
	if (TheRate == 44100 && Pmb8876Dsp::OpenPlayback(1, 48000) != KErrInUse) {
		Pmb8876Dsp::ClosePlayback();
		Kern::Printf("DSP oscillator regression result 1");
		return;
	}
	TheNext->SetFunction(TheRate ? Send : Advance);
	TheNext->Enque();
}

static void Start(TAny*) {
	TInt r = Pmb8876Dsp::SetPlaybackVolume(10, 0);
	if (r == KErrNone)
		r = Pmb8876Dsp::OpenTone();
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	_LIT(KName, "Oscillators");
	TInt r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	TheNext = new TDfc(Start, NULL, TheQueue, 1);
	if (!TheNext)
		return KErrNoMemory;
	TheNext->Enque();
	return KErrNone;
}
