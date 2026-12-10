#include "pmb8876_priv.h"

DECLARE_STANDARD_ASSP()

EXPORT_C Pmb8876Assp::Pmb8876Assp() {
}

EXPORT_C TMachineStartupType Pmb8876Assp::StartupReason() {
	return EStartupColdReset;
}

EXPORT_C void Pmb8876Assp::Init1() {
	Pmb8876Interrupt::Init1();
	RTC_CLC = KRtcClcRmc << MOD_CLC_RMC_SHIFT;
	Kern::SetInitialTimeHandler(Pmb8876RtcInitialTime);
}

EXPORT_C void Pmb8876Assp::Init3() {
	iTimerQ = NTimerQ::TimerAddress();
	TInt r = Interrupt::Bind(VIC_TPU_INT0_IRQ, MsTimerTick, this);
	if (r != KErrNone)
		Kern::Fault("BindMsTick", r);

	// The TPU counter wraps once per tick; INT0 compares with 0, so it requests an interrupt at each wrap
	TPU_PARAM = 0;
	TPU_CLC = KTpuClcRmc << MOD_CLC_RMC_SHIFT;
	TPU_GSMCLK1 = KTpuGsmClkK;
	TPU_GSMCLK2 = KTpuGsmClkL;
	TPU_GSMCLK3 = TPU_GSMCLK3_LOAD | TPU_GSMCLK3_INIT;
	TPU_OVERFLOW = KTpuTicksPerMsTick - 1;
	TPU_INT(0) = 0;
	TPU_SRC(0) = MOD_SRC_CLRR;
	TPU_SRC(0) = MOD_SRC_SRE;

	r = Interrupt::Enable(VIC_TPU_INT0_IRQ);
	if (r != KErrNone)
		Kern::Fault("EnableMsTick", r);
	TPU_PARAM = TPU_PARAM_TINI | TPU_PARAM_FDIS;
}

void Pmb8876Assp::MsTimerTick(TAny* aAssp) {
	TPU_SRC(0) = MOD_SRC_CLRR | MOD_SRC_SRE;
	Pmb8876Assp& me = *static_cast<Pmb8876Assp*>(aAssp);
	static_cast<NTimerQ*>(me.iTimerQ)->Tick();
	me.MsTick();
}

EXPORT_C void Pmb8876Assp::MsTick() {
}

EXPORT_C void Pmb8876Assp::DebugOutput(TUint aChar) {
	while (((USART_FSTAT(USART0) & USART_FSTAT_TXFFL) >> USART_FSTAT_TXFFL_SHIFT) >= KUsartTxFifoSize)
		;
	USART_TXB(USART0) = aChar;
}

// The interrupt that ends the wait is taken once interrupts are restored, so none is lost before the wait. A DMA
// transfer needs the SDRAM, so it rules out the light sleep.
EXPORT_C void Pmb8876Assp::Idle() {
	TInt irq = NKern::DisableAllInterrupts();
	if (DMAC_EN_CHAN == 0)
		Pmb8876LightSleep();
	else
		Pmb8876WaitForInterrupt();
	NKern::RestoreInterrupts(irq);
}

EXPORT_C TInt Pmb8876Assp::MsTickPeriod() {
	return KMsTickPeriod;
}

EXPORT_C TUint32 Pmb8876Assp::NanoWaitCalibration() {
	return KNanoWaitLoopCycles * 1000000000u / KHwCpuHz;
}
