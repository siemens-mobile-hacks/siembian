#include "pmb8876_priv.h"
#include <pmb8876_nor.h>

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
	Pmb8876SleepInit();

	TInt r = Interrupt::Bind(VIC_TPU_INT0_IRQ, MsTimerTick, this);
	if (r != KErrNone)
		Kern::Fault("BindMsTick", r);

	// EL71 v45 A07FE55C initializes the event bank once, before L1 takes ownership of INT1.
	const TUint16 events[] = {0xfe00, 0, 0, 0x7e00, 0x7ff8, 0x1000};
	const TInt eventCount = sizeof(events) / sizeof(events[0]);
	const TInt bankWords = TPU_RAM_SIZE / (2 * sizeof(TUint32));
	TPU_CLC = 1 << MOD_CLC_RMC_SHIFT;
	TPU_PARAM = 0;
	TPU_GSMCLK1 = 1 << TPU_GSMCLK1_K_SHIFT;
	TPU_GSMCLK2 = KTpuGsmClkL << TPU_GSMCLK2_L_SHIFT;
	TPU_GSMCLK3 = TPU_GSMCLK3_INIT;
	for (TInt i = 0; i < bankWords; ++i)
		TPU_RAM(bankWords + i) = i < eventCount ? events[i] : 0;
	TPU_EAPB = 0;
	TPU_EAPT = eventCount;
	TPU_TGER = 0x80000000;
	TPU_OVERFLOW = KTpuFrameCounts - 1;
	TPU_OFFSET = 0;
	TPU_SRC(0) = MOD_SRC_CLRR;
	TPU_INT(0) = 0;
	TPU_INT(1) = 30000;
	TPU_PARAM = TPU_PARAM_TINI | TPU_PARAM_FDIS;

	r = Interrupt::Enable(VIC_TPU_INT0_IRQ);
	if (r != KErrNone)
		Kern::Fault("EnableMsTick", r);
	TPU_SRC(0) = MOD_SRC_CLRR | MOD_SRC_SRE;
}

EXPORT_C const TPmb8876BootData& Pmb8876Assp::BootData() {
	return *reinterpret_cast<const TPmb8876BootData*>(Kern::SuperPage().iMachineData);
}

EXPORT_C void Pmb8876Assp::Init3() {
	iAlarmStartup = Pmb8876RtcAlarmStartup();
	iTimerQ = static_cast<NTimerQ*>(NTimerQ::TimerAddress());
	Pmb8876Nor::Init();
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

TBool Pmb8876Usart0Active() {
	if (USART_FSTAT(USART0) & USART_FSTAT_TXFFL)
		return ETrue;
	return (GPIO_PIN(GPIO_USART0_TXD) & (GPIO_OS | GPIO_PS)) == GPIO_OS_ALT0;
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
