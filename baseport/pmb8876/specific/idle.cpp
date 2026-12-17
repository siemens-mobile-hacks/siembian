#include "pmb8876_priv.h"

static TUint32 ActiveClocks;

EXPORT_C void Pmb8876Assp::SetClockActive(TPmb8876Clock aClock, TBool aActive) {
	TInt irq = NKern::DisableAllInterrupts();
	if (aActive) {
		ActiveClocks |= aClock;
	} else {
		ActiveClocks &= ~aClock;
	}
	NKern::RestoreInterrupts(irq);
}

EXPORT_C void Pmb8876Assp::Idle() {
	TInt irq = NKern::DisableAllInterrupts();
	TUint32 start = STM_TIM0;
	// EL71 v45 A04D7CF4 excludes DMA and CAMIF from SDRAM self-refresh.
	if (DMAC_EN_CHAN || (ActiveClocks & EClockCamif)) {
		Pmb8876WaitForInterrupt();
	} else {
		Pmb8876LightSleep();
	}
	Pmb8876ClockIdle(STM_TIM0 - start);
	NKern::RestoreInterrupts(irq);
}
