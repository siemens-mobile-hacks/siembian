#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#include "../midi_channel.h"
#include "bank_data.h"

enum TPhase { ECorrupt, ETimeout, ELostIrq, EReload };
static TPhase ThePhase;
static TDynamicDfcQue* TheQueue;
static TDfc* TheStep;
static NTimer TheDelay;
static TUint32 TheStartedUs;
static volatile TUint16* const TheMailbox = reinterpret_cast<volatile TUint16*>(DSP_RAM_BASE) + 0x5db;

static void Start();
static void Complete(TInt aResult);

static void Restart(TAny*) {
	TUint16 word;
	TInt r = Pmb8876Dsp::ReadData(0x1398, &word, 1);
	if (r != KErrNone || TheMailbox[0] != 0xffff || word != (KBank[2] ^ 1)) {
		Kern::Printf("MIDI recovery regression result 7");
		return;
	}
	r = DspRestartAudio();
	if (r != KErrNone || Pmb8876Dsp::OpenMidi(Complete) != KErrNotReady) {
		Kern::Printf("MIDI recovery regression result 2");
		return;
	}
	r = Pmb8876Dsp::ReadData(0x1398, &word, 1);
	if (r != KErrNone) {
		Kern::Printf("MIDI recovery regression result %d", r);
		return;
	}
	Kern::Printf("MIDI first word after reset %04x, expected after reload %04x", word, KBank[2]);
	ThePhase = EReload;
	Start();
}

static TInt ReplaceInstrument() {
	TInt words = KBank[0] + 1;
	for (TInt i = 0; i < words; ++i)
		TheMailbox[i + 1] = KBank[i];
	TheMailbox[3] = KBank[2] ^ 1;
	TheMailbox[0] = 0x8000 | words;
	TInt r = DspCommand(2, 28, NULL, 0);
	if (r != KErrNone)
		return r;
	TheStep->SetFunction(Restart);
	return TheDelay.OneShot(NKern::TimerTicks(12), *TheStep);
}

static void ClosePcm(TAny*) {
	TInt r = Pmb8876Dsp::ClosePlayback();
	if (r != KErrNone) {
		Kern::Printf("MIDI recovery regression result %d", r);
		return;
	}
	ThePhase = ETimeout;
	Start();
}

static void Complete(TInt aResult) {
	static const TInt KExpected[] = { KErrCorrupt, KErrTimedOut, KErrNone, KErrNone };
	TUint32 elapsed = STM_TIM0 - TheStartedUs;
	Kern::Printf("MIDI recovery phase %d result %d in %u us", ThePhase, aResult, elapsed);
	TInt expected = KExpected[ThePhase];
	if (aResult != expected) {
		Kern::Printf("MIDI recovery regression result 1");
		return;
	}
	if ((ThePhase == ELostIrq || ThePhase == ETimeout) && (elapsed < 95000 || elapsed > 180000)) {
		Kern::Printf("MIDI recovery regression result 9");
		return;
	}
	if (ThePhase == ECorrupt) {
		if (elapsed >= 80000) {
			Kern::Printf("MIDI recovery regression result 10");
			return;
		}
		if (Pmb8876Dsp::LoadMidiBank(TheQueue, Complete) != KErrInUse || TheMailbox[0] != 0x1234) {
			Kern::Printf("MIDI recovery regression result 8");
			return;
		}
		TInt r = Pmb8876Dsp::WritePlayback(NULL, 0);
		if (r != KErrNone) {
			Kern::Printf("MIDI recovery regression result %d", r);
			return;
		}
		TheStep->SetFunction(ClosePcm);
		Pmb8876Dsp::NotifyPlayback(0, TheStep);
		return;
	}
	if (ThePhase == ELostIrq || ThePhase == EReload) {
		TInt r = CheckBank();
		if (r == KErrNone)
			r = Pmb8876Dsp::LoadMidiBank(TheQueue, Complete);
		if (r != KErrNone || ThePhase == EReload) {
			Kern::Printf("MIDI recovery regression result %d", r);
			return;
		}
		r = ReplaceInstrument();
		if (r != KErrNone)
			Kern::Printf("MIDI recovery regression result %d", r);
		return;
	}
	ThePhase = ELostIrq;
	Start();
}

static void Fault(TAny*) {
	TUint16 status = TheMailbox[0];
	if (ThePhase == ELostIrq) {
		SCU_DSP_SRC(1) = MOD_SRC_CLRR | MOD_SRC_SRE;
	} else if (status == 0xffff) {
		TheMailbox[0] = ThePhase == ECorrupt ? 0x1234 : 0x80ff;
	}
	TInt r = Interrupt::Enable(VIC_SCU_DSP1_IRQ);
	if (r != KErrNone || status != 0xffff)
		Kern::Printf("MIDI recovery regression result 3, mailbox %04x", status);
}

static void Start() {
	TBool inject = ThePhase != EReload;
	if (inject && Interrupt::Disable(VIC_SCU_DSP1_IRQ) != KErrNone) {
		Kern::Printf("MIDI recovery regression result 4");
		return;
	}
	TheStartedUs = STM_TIM0;
	TInt r = Pmb8876Dsp::LoadMidiBank(TheQueue, Complete);
	if (r != KRequestPending || DspRestartAudio() != KErrInUse) {
		if (inject)
			Interrupt::Enable(VIC_SCU_DSP1_IRQ);
		Kern::Printf("MIDI recovery regression result 5, load %d", r);
		return;
	}
	if (!inject)
		return;
	TheStep->SetFunction(Fault);
	if (TheDelay.OneShot(NKern::TimerTicks(12), *TheStep) != KErrNone) {
		Interrupt::Enable(VIC_SCU_DSP1_IRQ);
		Kern::Printf("MIDI recovery regression result 6");
	}
}

static void Opened(TInt aResult) {
	if (aResult != KErrNone) {
		Kern::Printf("MIDI recovery regression result %d", aResult);
		return;
	}
	Start();
}

static void OpenPcm(TAny*) {
	TInt r = Pmb8876Dsp::OpenPlayback();
	if (r != KRequestPending)
		Opened(r);
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = DspInit();
	if (r != KErrNone)
		return r;
	_LIT(KName, "MidiRecovery");
	r = Kern::DynamicDfcQCreate(TheQueue, 27, KName);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::InitAudio(TheQueue, Opened);
	if (r != KErrNone)
		return r;
	TheStep = new TDfc(OpenPcm, NULL, TheQueue, 1);
	if (!TheStep)
		return KErrNoMemory;
	TheStep->Enque();
	return KErrNone;
}
