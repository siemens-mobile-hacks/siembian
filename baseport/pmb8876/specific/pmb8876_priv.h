#ifndef __PMB8876_PRIV_H__
#define __PMB8876_PRIV_H__

#include <arm.h>
#include <pmb8876.h>
#include <pmb8876_clock.h>
#include <pmb8876_assp.h>

// VIC priority 0 disables an interrupt
const TUint32 KVicConPriorityLowest = 1;

const TUint32 KUsartTxFifoSize = 8;

// TPU: with RMC 1, K 1 and L 2 its counter runs at fSYS / 12, and OVERFLOW has 15 bits
// (pmb887x-emu bsp/unit/tpu/frame-timing.c)
const TUint32 KTpuClcRmc = 1;
const TUint32 KTpuGsmClkK = 1;
const TUint32 KTpuGsmClkL = 2;
const TUint32 KTpuFsysDivider = 12;
const TUint32 KTpuOverflowMax = 32767;

// The kernel delay loop is a subtraction and a taken branch: 1 + 3 cycles on the ARM926EJ-S
const TUint32 KNanoWaitLoopCycles = 4;

const TUint32 KRtcClcRmc = 1;

// The GPTU runs from fFPI2 (pmb887x-emu bsp/unit/gptu/clock.c); with RMC 12 it counts at the rate of the TPU counter
const TUint32 KGptuClcRmc = 12;
__ASSERT_COMPILE(KHwFpi2Hz / KGptuClcRmc == KHwFsysHz / KTpuFsysDivider);

const TInt KMsTickPeriod = 3000;
const TUint32 KTpuTicksPerMsTick = KHwFsysHz / 1000000 * KMsTickPeriod / KTpuFsysDivider;
__ASSERT_COMPILE(KHwFsysHz % 1000000 == 0 && KHwFsysHz / 1000000 * KMsTickPeriod % KTpuFsysDivider == 0);
__ASSERT_COMPILE(KTpuTicksPerMsTick - 1 <= KTpuOverflowMax);

class Pmb8876Interrupt : public Interrupt {
public:
	static void Init1();
	static void IrqDispatch();
	static void FiqDispatch();
	static void Spurious(TAny* aId);
public:
	static SInterruptHandler Handlers[VIC_IRQ_COUNT];
};

void Pmb8876WaitForInterrupt();
void Pmb8876LightSleep();
void Pmb8876IdleInit();
void Pmb8876NorInit();
void Pmb8876AdcInit();
extern "C" TUint16 NorFlashRun(TNorCommand* aCommand);
extern "C" const TUint8 NorFlashRunEnd[];
void Pmb8876ClockInit();
void Pmb8876ClockTick();
void Pmb8876ClockIdle(TUint32 aIdleUs);
TBool Pmb8876RtcAlarmStartup();
TInt Pmb8876RtcInitialTime();

#endif
