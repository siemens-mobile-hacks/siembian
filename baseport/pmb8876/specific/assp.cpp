// PMB8876 (S-Gold2) variant: the Asic implementation.

#include "pmb8876_priv.h"

GLDEF_D Pmb8876 TheVariant;

DECLARE_STANDARD_ASSP()

EXPORT_C Asic* VariantInitialise()
	{
	return &TheVariant;
	}

TMachineStartupType Pmb8876::StartupReason()
	{
	return EStartupColdReset;
	}

void Pmb8876::Init1()
	{
	Pmb8876Interrupt::Init1();
	}

void Pmb8876::Init3()
	{
	TInt r = Interrupt::Bind(VIC_TPU_INT0_IRQ, MsTimerTick, NTimerQ::TimerAddress());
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

void Pmb8876::MsTimerTick(TAny* aTimerQ)
	{
	TPU_SRC(0) = MOD_SRC_CLRR | MOD_SRC_SRE;
	((NTimerQ*)aTimerQ)->Tick();
	}

void Pmb8876::DebugOutput(TUint aChar)
	{
	while (((USART_FSTAT(USART0) & USART_FSTAT_TXFFL) >> USART_FSTAT_TXFFL_SHIFT) >= KUsartTxFifoSize)
		;
	USART_TXB(USART0) = aChar;
	}

// The interrupt that ends the wait is taken once interrupts are restored, so none is lost before the wait
void Pmb8876::Idle()
	{
	TInt irq = NKern::DisableAllInterrupts();
	Pmb8876WaitForInterrupt();
	NKern::RestoreInterrupts(irq);
	}

TInt Pmb8876::MsTickPeriod()
	{
	return KMsTickPeriod;
	}

// The real time clock is not supported yet
TInt Pmb8876::SystemTimeInSecondsFrom2000(TInt& /*aTime*/)
	{
	return KErrNotSupported;
	}

TInt Pmb8876::SetSystemTimeInSecondsFrom2000(TInt /*aTime*/)
	{
	return KErrNotSupported;
	}

// The boot ROM does not program the CGU, so the CPU runs from the 26 MHz oscillator: two cycles take 77 ns
TUint32 Pmb8876::NanoWaitCalibration()
	{
	return 77;
	}

TInt Pmb8876::VariantHal(TInt /*aFunction*/, TAny* /*a1*/, TAny* /*a2*/)
	{
	return KErrNotSupported;
	}

TPtr8 Pmb8876::MachineConfiguration()
	{
	return TPtr8((TUint8*)&Kern::MachineConfig(), sizeof(TMachineConfig), sizeof(TMachineConfig));
	}
