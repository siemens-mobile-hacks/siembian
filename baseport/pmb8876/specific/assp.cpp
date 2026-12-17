#include "pmb8876_priv.h"

static volatile TBool DebugUartClaimed;
static TUint32 DebugControl;
static TUint32 DebugReload;
static TUint32 DebugFraction;
static TUint32 DebugRxFifo;
static TUint32 DebugTxFifo;

DECLARE_STANDARD_ASSP()

EXPORT_C Pmb8876Assp::Pmb8876Assp() : iTimerQ(NULL) {
}

EXPORT_C TMachineStartupType Pmb8876Assp::StartupReason() {
	return EStartupColdReset;
}

EXPORT_C void Pmb8876Assp::Init1() {
	Pmb8876Interrupt::Init1();
	RTC_CLC = KRtcClcRmc << MOD_CLC_RMC_SHIFT;
	Kern::SetInitialTimeHandler(Pmb8876RtcInitialTime);
	Pmb8876ClockInit();

	TInt r = Interrupt::Bind(VIC_TPU_INT0_IRQ, MsTimerTick, this);
	if (r != KErrNone)
		Kern::Fault("BindMsTick", r);

	// The TPU counter wraps once per tick; INT0 compares with 0, so it requests an interrupt at each wrap
	TPU_CLC = KTpuClcRmc << MOD_CLC_RMC_SHIFT;
	TPU_PARAM = 0;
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

EXPORT_C void Pmb8876Assp::Init3() {
	iAlarmStartup = Pmb8876RtcAlarmStartup();
	Pmb8876IdleInit();
	iTimerQ = static_cast<NTimerQ*>(NTimerQ::TimerAddress());
	Pmb8876NorInit();
	Pmb8876AdcInit();
}

void Pmb8876Assp::MsTimerTick(TAny* aAssp) {
	TPU_SRC(0) = MOD_SRC_CLRR | MOD_SRC_SRE;
	Pmb8876Assp& me = *static_cast<Pmb8876Assp*>(aAssp);
	me.MsTick();
	// The frame IRQ services the board during RTC startup, before the kernel starts its timer queue.
	if (me.iTimerQ) {
		me.iTimerQ->Tick();
		Pmb8876ClockTick();
	}
}

EXPORT_C void Pmb8876Assp::MsTick() {
}

EXPORT_C TInt Pmb8876Assp::ClaimDebugUart() {
	TInt irq = NKern::DisableAllInterrupts();
	if (DebugUartClaimed) {
		NKern::RestoreInterrupts(irq);
		return KErrInUse;
	}
	if ((GPIO_PIN(GPIO_USART0_RXD) & (GPIO_IS | GPIO_PS)) != GPIO_IS_ALT0 ||
		(GPIO_PIN(GPIO_USART0_TXD) & (GPIO_OS | GPIO_PS)) != GPIO_OS_ALT0) {
		NKern::RestoreInterrupts(irq);
		return KErrNotReady;
	}
	DebugUartClaimed = ETrue;
	DebugControl = USART_CON(USART0);
	DebugReload = USART_BG(USART0);
	DebugFraction = USART_FDV(USART0);
	DebugRxFifo = USART_RXFCON(USART0);
	DebugTxFifo = USART_TXFCON(USART0);
	NKern::RestoreInterrupts(irq);
	return KErrNone;
}

EXPORT_C void Pmb8876Assp::ReleaseDebugUart() {
	TInt irq = NKern::DisableAllInterrupts();
	USART_CON(USART0) = DebugControl & ~USART_CON_CON_R;
	USART_BG(USART0) = DebugReload;
	USART_FDV(USART0) = DebugFraction;
	USART_CON(USART0) = DebugControl;
	USART_RXFCON(USART0) = DebugRxFifo | USART_RXFCON_RXFFLU;
	USART_TXFCON(USART0) = DebugTxFifo | USART_TXFCON_TXFFLU;
	DebugUartClaimed = EFalse;
	NKern::RestoreInterrupts(irq);
}

EXPORT_C void Pmb8876Assp::DebugOutput(TUint aChar) {
	if (DebugUartClaimed)
		return;
	while (((USART_FSTAT(USART0) & USART_FSTAT_TXFFL) >> USART_FSTAT_TXFFL_SHIFT) >= KUsartTxFifoSize)
		;
	TInt irq = NKern::DisableAllInterrupts();
	if (!DebugUartClaimed)
		USART_TXB(USART0) = aChar;
	NKern::RestoreInterrupts(irq);
}

EXPORT_C TInt Pmb8876Assp::MsTickPeriod() {
	return KMsTickPeriod;
}

EXPORT_C TUint32 Pmb8876Assp::NanoWaitCalibration() {
	return KNanoWaitLoopCycles * 1000000000u / KHwCpuHz;
}
