// PMB8876 (S-Gold2) variant: the Asic implementation, the interrupt dispatcher and the module registers it uses.

#ifndef __PMB8876_PRIV_H__
#define __PMB8876_PRIV_H__

#include <arm.h>
#include <assp.h>
#include <pmb8876.h>

// The service request control of a module interrupt source (MOD_SRC)
const TUint32 KModSrcSre = 0x00001000;
const TUint32 KModSrcClrr = 0x00004000;

// VIC
const TUint KHoVicIrqAck = 0x14;
const TUint KHoVicIrqCurrent = 0x1C;
const TUint KHoVicCon = 0x30;				// one word per interrupt
const TUint32 KVicConPriority = 1;			// the lowest priority that enables the interrupt

// USART
const TUint KHoUsartTxb = 0x20;
const TUint KHoUsartFstat = 0x48;
const TUint32 KUsartFstatTxffl = 0x00000F00;
const TUint32 KUsartFstatTxfflShift = 8;
const TUint32 KUsartFifoSize = 8;

// TPU: with RMC 1, K 1 and L 2 its counter runs at fSYS / 12 = 13 MHz / 6 (bsp/unit/tpu)
const TUint KHoTpuClc = 0x00;
const TUint KHoTpuOverflow = 0x20;
const TUint KHoTpuInt0 = 0x24;
const TUint KHoTpuParam = 0x5C;
const TUint KHoTpuGsmClk1 = 0x68;
const TUint KHoTpuGsmClk2 = 0x6C;
const TUint KHoTpuGsmClk3 = 0x70;
const TUint KHoTpuSrc0 = 0xF8;
const TUint32 KTpuClcRmc1 = 0x00000100;
const TUint32 KTpuGsmClkK = 1;
const TUint32 KTpuGsmClkL = 2;
const TUint32 KTpuGsmClk3LoadInit = 0x00000003;
const TUint32 KTpuParamTiniFdis = 0x00000003;

// 3 ms is the shortest tick of a whole number of microseconds and counter ticks: 6500 ticks of 13 MHz / 6
const TInt KMsTickPeriod = 3000;
const TUint32 KTpuTicksPerMsTick = 6500;

class Pmb8876Interrupt : public Interrupt
	{
public:
	static void Init1();
	static void IrqDispatch();
	static void FiqDispatch();
	static void Spurious(TAny* aId);
public:
	static SInterruptHandler Handlers[KPmb8876InterruptCount];
	};

class Pmb8876 : public Asic
	{
public:
	virtual TMachineStartupType StartupReason();
	virtual void Init1();
	virtual void Init3();
	virtual void DebugOutput(TUint aChar);
	virtual void Idle();
	virtual TInt MsTickPeriod();
	virtual TInt SystemTimeInSecondsFrom2000(TInt& aTime);
	virtual TInt SetSystemTimeInSecondsFrom2000(TInt aTime);
	virtual TUint32 NanoWaitCalibration();
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
private:
	static void MsTimerTick(TAny* aTimerQ);
	};

void Pmb8876WaitForInterrupt();

#endif
