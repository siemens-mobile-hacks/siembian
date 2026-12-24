#include "pmb8876_priv.h"
#include "sleep.h"
#include <kernel/cache.h>

enum TSleepState {
	ESleepDisabled,
	ESleepCalibrating,
	ESleepReady
};

extern "C" const TUint8 LightSleepEnd[];
static void (*LightSleep)() = Pmb8876WaitForInterrupt;

static TUint32 ActiveClocks;
static TSleepState SleepState;
static TInt CalibrationFailures;

EXPORT_C void Pmb8876Assp::SetClockActive(TPmb8876Clock aClock, TBool aActive) {
	TInt irq = NKern::DisableAllInterrupts();
	if (aActive) {
		ActiveClocks |= aClock;
	} else {
		ActiveClocks &= ~aClock;
	}
	NKern::RestoreInterrupts(irq);
}

static void WakeIsr(TAny* /*aPtr*/) {
	SCCU_WAKE_SRC |= MOD_SRC_CLRR;
}

static void StartCalibration() {
	SCCU_SLPCTRL &= ~SCCU_SLPCTRL_SLPRST;
	SCCU_SLPCTRL &= ~SCCU_SLPCTRL_SLPSTP;
	SCCU_SLPCTRL &= ~SCCU_SLPCTRL_REFEN;
	SCCU_SLPCTRL |= SCCU_SLPCTRL_REFEN;
	SleepState = ESleepCalibrating;
}

void Pmb8876SleepInit() {
	TInt size = SccuSleepEnd - reinterpret_cast<const TUint8*>(&SccuSleep);
	if (size <= 0 || TUint(size) > KHwLinSeparation)
		Kern::Fault("SccuCode", size);
	memcpy(reinterpret_cast<TAny*>(KHwSleepPage), reinterpret_cast<const TAny*>(&SccuSleep), size);
	Cache::IMB_Range(KHwSleepPage, size);

	const TUint8* code = reinterpret_cast<const TUint8*>(&Pmb8876LightSleep);
	TInt length = LightSleepEnd - code;
	if (length <= 0 || TUint(size + length) > KHwLinSeparation)
		Kern::Fault("LightCode", length);
	TLinAddr address = KHwSleepPage + size;
	memcpy(reinterpret_cast<TAny*>(address), code, length);
	Cache::IMB_Range(address, length);
	LightSleep = reinterpret_cast<void (*)()>(address);
}

EXPORT_C void Pmb8876Assp::InitSleep() {
	SetClockActive(EClockL1, ETrue);
	SCU_CLC = 2 << MOD_CLC_RMC_SHIFT;
	SCCU_SLPCTRL = SCCU_SLPCTRL_HWACTDI;
	SCCU_HWWAKEUP = (1u << 16) | SCCU_HWWAKEUP_RTC_EN | SCCU_HWWAKEUP_KPD_EN | SCCU_HWWAKEUP_SIM_EN;
	// EL71 v45 A054EB94 writes the two undocumented SPCR bits separately.
	SCCU_SPCR = SCCU_SPCR_DREN;
	SCCU_SPCR |= 0x80;
	SCCU_SPCR |= 0x10;
	SCCU_WAIT = (1 << SCCU_WAIT_PREWUP_SHIFT) | SCCU_WAIT_WAIT;
	TInt r = Interrupt::Bind(VIC_SCCU_WAKE_IRQ, WakeIsr, NULL);
	if (r == KErrNone)
		r = Interrupt::Enable(VIC_SCCU_WAKE_IRQ);
	if (r != KErrNone)
		Kern::Fault("SccuWake", r);
	SCCU_WAKE_SRC |= MOD_SRC_SRE | MOD_SRC_CLRR;
	StartCalibration();
}

static void CheckCalibration() {
	TUint32 control = SCCU_SLPCTRL;
	if (!(control & SCCU_SLPCTRL_REFERR)) {
		if (control & SCCU_SLPCTRL_REFEN)
			return;
		TUint32 ref = SCCU_REF;
		if ((ref & (1u << 23)) && (ref & SCCU_REF_REFOUT) > 16) {
			CalibrationFailures = 0;
			SleepState = ESleepReady;
			return;
		}
	}
	if (++CalibrationFailures == 10)
		Kern::Fault("SccuRef", KErrNotReady);
	StartCalibration();
}

static TInt SleepFrames(TInt aRequest) {
	TUint32 int1 = TPU_SRC(1) & MOD_SRC_SRE;
	TPU_SRC(1) &= ~MOD_SRC_SRE;
	LightSleep();
	TInt frames = 0;
	if ((TPU_SRC(0) & MOD_SRC_SRR) && (VIC_IRQ_CON & VIC_IRQ_CON_NUM) == VIC_TPU_INT0_IRQ) {
		TPU_SRC(0) = MOD_SRC_CLRR | MOD_SRC_SRE;
		typedef TInt (*TSleepRun)(TInt);
		TSleepRun run = reinterpret_cast<TSleepRun>(KHwSleepPage);
		frames = run(aRequest - 2) + 2;
	}
	if (int1)
		TPU_SRC(1) |= MOD_SRC_SRE;
	return frames;
}

EXPORT_C void Pmb8876Assp::Idle() {
	TInt irq = NKern::DisableAllInterrupts();
	TUint32 start = STM_TIM0;
	TUint32 clocks = ActiveClocks;
	TClockSleepDepth depth = Pmb8876ClockSleepDepth();
	if (SleepState == ESleepReady)
		ActiveClocks |= EClockL1;

	TInt frames = 0;
	if (depth == EClockWfi || DMAC_EN_CHAN || (clocks & EClockCamif)) {
		Pmb8876WaitForInterrupt();
	} else if (SleepState != ESleepReady) {
		if (SleepState == ESleepCalibrating)
			CheckCalibration();
		LightSleep();
	} else if (depth == EClockLight || (clocks & KDeepSleepMask) || Pmb8876Usart0Active() || (VIC_IRQ_CON & VIC_IRQ_CON_PRIORITY)) {
		LightSleep();
	} else {
		TUint32 elapsed = 0;
		TInt watchdog = WatchdogSleepLimit(elapsed);
		TInt idle = NTimerQ::IdleTime();
		TInt request = SleepRequest(idle, watchdog);
		if (request && !(VIC_IRQ_CON & VIC_IRQ_CON_PRIORITY)) {
			frames = SleepFrames(request);
			if (frames > idle)
				Kern::Fault("SccuFrames", frames);
			if (frames) {
				NTimerQ::Advance(frames);
				CorrectWatchdog(elapsed, frames);
			}
		} else {
			LightSleep();
		}
	}
	Pmb8876ClockIdle(STM_TIM0 - start, frames);
	NKern::RestoreInterrupts(irq);
}
