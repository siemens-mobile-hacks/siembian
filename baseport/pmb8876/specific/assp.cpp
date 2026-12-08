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
	TInt r = Interrupt::Bind(EIntTpuInt0, MsTimerTick, NTimerQ::TimerAddress());
	if (r != KErrNone)
		Kern::Fault("BindMsTick", r);

	// The TPU counter wraps once per tick; INT0 compares with 0, so it requests an interrupt at each wrap
	AsspRegister::Write32(KHwBaseTpu + KHoTpuParam, 0);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuClc, KTpuClcRmc1);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuGsmClk1, KTpuGsmClkK);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuGsmClk2, KTpuGsmClkL);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuGsmClk3, KTpuGsmClk3LoadInit);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuOverflow, KTpuTicksPerMsTick - 1);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuInt0, 0);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuSrc0, KModSrcClrr);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuSrc0, KModSrcSre);

	r = Interrupt::Enable(EIntTpuInt0);
	if (r != KErrNone)
		Kern::Fault("EnableMsTick", r);
	AsspRegister::Write32(KHwBaseTpu + KHoTpuParam, KTpuParamTiniFdis);
	}

void Pmb8876::MsTimerTick(TAny* aTimerQ)
	{
	AsspRegister::Write32(KHwBaseTpu + KHoTpuSrc0, KModSrcClrr | KModSrcSre);
	((NTimerQ*)aTimerQ)->Tick();
	}

void Pmb8876::DebugOutput(TUint aChar)
	{
	TUint32 txFifoLevel;
	do
		txFifoLevel = (AsspRegister::Read32(KHwBaseUsart0 + KHoUsartFstat) & KUsartFstatTxffl) >> KUsartFstatTxfflShift;
	while (txFifoLevel >= KUsartFifoSize);
	AsspRegister::Write32(KHwBaseUsart0 + KHoUsartTxb, aChar);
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
