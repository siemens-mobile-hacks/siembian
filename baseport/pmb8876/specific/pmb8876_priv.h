#ifndef __PMB8876_PRIV_H__
#define __PMB8876_PRIV_H__

#include <arm.h>
#include <pmb8876.h>
#include <pmb8876_clock.h>
#include <pmb8876_assp.h>

// VIC priority 0 disables an interrupt
const TUint32 KVicConPriorityLowest = 1;

const TUint32 KUsartTxFifoSize = 8;

// The kernel delay loop is a subtraction and a taken branch: 1 + 3 cycles on the ARM926EJ-S
const TUint32 KNanoWaitLoopCycles = 4;

const TUint32 KRtcClcRmc = 1;
const TUint32 KTpuFrameCounts = 10000;
const TUint32 KTpuGsmClkL = 4;
const TUint32 KTpuFramePriority = 8;
const TInt KMsTickPeriod = NK_TICK_NUMERATOR_US / NK_TICK_DENOMINATOR;
__ASSERT_COMPILE(KTpuFrameCounts * KTpuGsmClkL * 6 * NK_TICK_DENOMINATOR ==
	(KHwFsysHz / 1000000) * NK_TICK_NUMERATOR_US);

const TLinAddr KIrqHandlers = KHwIrqPage + KHwLinSeparation / 2;

class Pmb8876Interrupt : public Interrupt {
public:
	static void Init1();
	static void IrqDispatch();
	static void Spurious(TAny* aId);
public:
	static SInterruptHandler* const Handlers;
};

void Pmb8876WaitForInterrupt();
void Pmb8876LightSleep();
void Pmb8876SleepInit();
TBool Pmb8876Usart0Active();
extern "C" TInt SccuSleep(TInt aTimer);
extern "C" const TUint8 SccuSleepEnd[];
void Pmb8876NorInit();
void Pmb8876AdcInit();
extern "C" TUint16 NorFlashRun(TNorCommand* aCommand);
extern "C" const TUint8 NorFlashRunEnd[];
extern const TUint32 KCguPhaseConfig;
typedef void (*TClockWrite)(volatile TUint32& aRegister, TUint32 aValue);
extern TClockWrite WriteClock;
void Pmb8876ClockInit();
void Pmb8876CpuFloor(TInt aLevel);
TClockSleepDepth Pmb8876ClockSleepDepth();
void Pmb8876ClockTick();
void Pmb8876ClockIdle(TUint32 aMeasuredUs, TInt aFrames);
TBool Pmb8876RtcAlarmStartup();
TInt Pmb8876RtcInitialTime();

#endif
