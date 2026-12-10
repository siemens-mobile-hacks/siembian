// PMB8876 (S-Gold2) ASSP: the interrupt dispatcher and the settings of the modules the ASSP drives.

#ifndef __PMB8876_PRIV_H__
#define __PMB8876_PRIV_H__

#include <arm.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>

// VIC: the lowest priority that enables an interrupt
const TUint32 KVicConPriorityLowest = 1;

// USART transmit FIFO depth
const TUint32 KUsartTxFifoSize = 8;

// TPU: with RMC 1, K 1 and L 2 its counter runs at fSYS / 12 = 13 MHz / 6 (pmb887x-dev bsp/unit/tpu)
const TUint32 KTpuClcRmc = 1;
const TUint32 KTpuGsmClkK = 1;
const TUint32 KTpuGsmClkL = 2;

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
	static SInterruptHandler Handlers[VIC_IRQ_COUNT];
	};

void Pmb8876WaitForInterrupt();

#endif
