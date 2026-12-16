#include "pmb8876_priv.h"

// Fewer idle ticks than this are not worth stopping the tick for; the upper bound keeps the GPTU count in range
const TInt KTicklessMinTicks = 4;
const TInt KTicklessMaxTicks = 1000;

static void IdleWakeIsr(TAny* /*aPtr*/) {
	GPTU_SRC(GPTU1, 6) = MOD_SRC_CLRR | MOD_SRC_SRE;
}

void Pmb8876IdleInit() {
	GPTU_CLC(GPTU1) = KGptuClcRmc << MOD_CLC_RMC_SHIFT;
	GPTU_T2CON(GPTU1) = 0;
	GPTU_T2RCCON(GPTU1) = 0;
	GPTU_SRSEL(GPTU1) = GPTU_SRSEL_SSR6_OUV_T2A;
	GPTU_SRC(GPTU1, 6) = MOD_SRC_CLRR | MOD_SRC_SRE;
	TInt r = Interrupt::Bind(VIC_GPTU1_SRC6_IRQ, IdleWakeIsr, NULL);
	if (r == KErrNone)
		r = Interrupt::Enable(VIC_GPTU1_SRC6_IRQ);
	if (r != KErrNone)
		Kern::Fault("IdleWakeIrq", r);
}

// A DMA transfer needs the SDRAM, so it rules out the light sleep
static void Sleep() {
	TUint32 start = STM_TIM0;
	if (DMAC_EN_CHAN == 0)
		Pmb8876LightSleep();
	else
		Pmb8876WaitForInterrupt();
	Pmb8876ClockIdle(STM_TIM0 - start);
}

// The TPU keeps counting with its interrupt masked, and the GPTU counts at the same rate from the sleep start, so the
// counter phases give the exact number of tick periods that passed. The last one stays pending at the TPU and runs as
// a normal tick once its interrupt is enabled again.
void Pmb8876Assp::SleepTickless(TInt aTicks) {
	Interrupt::Disable(VIC_TPU_INT0_IRQ);
	TUint32 phase = TPU_COUNTER;
	TUint32 sleepCounts = (aTicks + 1) * KTpuTicksPerMsTick - phase;
	GPTU_T2(GPTU1) = 0u - sleepCounts;
	GPTU_T012RUN(GPTU1) = GPTU_T012RUN_T2ASETR;

	Sleep();

	TUint32 elapsedCounts = GPTU_T2(GPTU1) + sleepCounts;
	TUint32 wakePhase = TPU_COUNTER;
	GPTU_T012RUN(GPTU1) = GPTU_T012RUN_T2ACLRR;
	GPTU_SRC(GPTU1, 6) = MOD_SRC_CLRR | MOD_SRC_SRE;

	TInt periods = (phase + elapsedCounts - wakePhase + KTpuTicksPerMsTick / 2) / KTpuTicksPerMsTick;
	TInt skipped = Min(periods - 1, aTicks);
	if (skipped > 0) {
		static_cast<NTimerQ*>(iTimerQ)->Advance(skipped);
		MsTicksSkipped(skipped);
	}
	Interrupt::Enable(VIC_TPU_INT0_IRQ);
}

// The interrupt that ends the wait is taken once interrupts are restored, so none is lost before the wait
EXPORT_C void Pmb8876Assp::Idle() {
	TInt irq = NKern::DisableAllInterrupts();
	TInt idleTicks = Min(Min(NTimerQ::IdleTime(), MsTickIdleLimit()), KTicklessMaxTicks);
	if (idleTicks >= KTicklessMinTicks)
		SleepTickless(idleTicks);
	else
		Sleep();
	NKern::RestoreInterrupts(irq);
}

EXPORT_C TInt Pmb8876Assp::MsTickIdleLimit() {
	return KMaxTInt;
}

EXPORT_C void Pmb8876Assp::MsTicksSkipped(TInt /*aTicks*/) {
}
