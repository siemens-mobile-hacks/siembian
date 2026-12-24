#include "pmb8876_priv.h"
#include "governor.h"
#ifdef __arm__
#include <kernel/cache.h>
#endif

// The CPU profiles of the phone firmware: only the ARM and AHB clocks and the EBU clock source change, so no other
// module needs to be reprogrammed. The EBU must be told when its clock is not the AHB clock (SCU_EBUCLC2) and runs
// its SDRAM clock mode SDCMSEL only at 52 MHz (SCU_EBUCLC1 handshake around EBU_CON).
const TUint32 KCguCon2CpuPath = CGU_CON2_CPU_DIV_EN | CGU_CON2_CPU_DIV | CGU_CON2_EBU_CLKSEL;
const TUint32 KCguCpuDivideBy2 = 1 << CGU_CON2_CPU_DIV_SHIFT;
const TUint32 KCguPhase2 = CGU_OSC_PHASE2_POWER_UP | CGU_OSC_PHASE2_BYPASS_N;
const TUint32 KScuEbuClcRequest = 1 << SCU_EBUCLC2_FLAG1_SHIFT;

// PHASE1 139 MHz (DSP), PHASE2 208 MHz (AHB at 208 MHz), PHASE3 52 MHz, PHASE4 96 MHz from the 104 MHz PLL
const TUint32 KCguPhaseConfig = (1 << CGU_CON0_PHASE1_K1_SHIFT) | (3 << CGU_CON0_PHASE1_K2_SHIFT) |
	(1 << CGU_CON0_PHASE2_K1_SHIFT) | (0 << CGU_CON0_PHASE2_K2_SHIFT) |
	(4 << CGU_CON0_PHASE3_K1_SHIFT) | (0 << CGU_CON0_PHASE3_K2_SHIFT) |
	(2 << CGU_CON0_PHASE4_K1_SHIFT) | (1 << CGU_CON0_PHASE4_K2_SHIFT);

static const TUint KCpuLevelHz[] = {52000000, 104000000, 208000000};

static volatile TPmb8876CpuLevel CpuLevel = ECpu104MHz;
static TCpuGovernor Governor;
static cpu_load CpuLoad;
static TNanoWaitHandler KernelNanoWait;

static inline __attribute__((always_inline)) void SetEbuClockAsync(TBool aAsync) {
	if (aAsync) {
		SCU_EBUCLC2 |= KScuEbuClcRequest;
	} else {
		SCU_EBUCLC2 &= ~KScuEbuClcRequest;
	}
	while ((SCU_EBUCLC2 & SCU_EBUCLC2_READY) == 0)
		;
}

static inline __attribute__((always_inline)) void SetSdramClockMode(TBool aSelect) {
	SCU_EBUCLC1 |= KScuEbuClcRequest;
	while ((SCU_EBUCLC1 & SCU_EBUCLC1_READY) == 0)
		;
	if (aSelect) {
		EBU_CON |= EBU_CON_SDCMSEL;
	} else {
		EBU_CON &= ~EBU_CON_SDCMSEL;
	}
	SCU_EBUCLC1 = 0;
}

static inline __attribute__((always_inline)) void SetAhbSource(TUint32 aSource) {
	CGU_CON1 = (CGU_CON1 & ~CGU_CON1_AHB_CLKSEL) | aSource;
}

static inline __attribute__((always_inline)) void SetCpuPath(TUint32 aPath) {
	CGU_CON2 = (CGU_CON2 & ~KCguCon2CpuPath) | aPath;
}

static inline __attribute__((always_inline)) void SelectCpu52MHz(TBool aWasAsync) {
	SetCpuPath(CGU_CON2_CPU_DIV_EN | KCguCpuDivideBy2 | CGU_CON2_EBU_CLKSEL_PLL);
	if (!aWasAsync)
		SetEbuClockAsync(ETrue);
	SetAhbSource(CGU_CON1_AHB_CLKSEL_PLL);
	CGU_OSC &= ~KCguPhase2;
	SetSdramClockMode(ETrue);
}

static inline __attribute__((always_inline)) void SelectCpu104MHz() {
	SetAhbSource(CGU_CON1_AHB_CLKSEL_PLL);
	SetEbuClockAsync(EFalse);
	SetCpuPath(CGU_CON2_EBU_CLKSEL_AHB);
	CGU_OSC &= ~KCguPhase2;
	SetSdramClockMode(EFalse);
}

// A clock switch in the tick ISR can shorten a calibrated loop. Time longer waits on the 1 MHz STM.
static void NanoWait(TUint32 aInterval) {
	if (aInterval <= 1000) {
		KernelNanoWait((aInterval << CpuLevel) / 2);
		return;
	}

	TUint32 start = STM_TIM0;
	TUint32 us = (aInterval - 1) / 1000 + 1;
	while (STM_TIM0 - start <= us)
		;
}

// The phase shifter output needs about a microsecond after power-up
static inline __attribute__((always_inline)) void SelectCpu208MHz(TBool aWasAsync) {
	if ((CGU_OSC & KCguPhase2) != KCguPhase2) {
		CGU_OSC |= KCguPhase2;
		TUint32 start = STM_TIM0;
		while (STM_TIM0 - start <= 1)
			;
	}
	SetCpuPath(KCguCpuDivideBy2 | CGU_CON2_EBU_CLKSEL_PLL);
	if (!aWasAsync)
		SetEbuClockAsync(ETrue);
	SetAhbSource(CGU_CON1_AHB_CLKSEL_PHASE2);
	SetSdramClockMode(EFalse);
}

// Keep the switch, its literal pools and the peripheral clock writer together.
__attribute__((section(".text.clock"), no_reorder, noinline))
static void SwitchCpuClock(TPmb8876CpuLevel aLevel, TBool aWasAsync) {
	switch (aLevel) {
		case ECpu52MHz:
			SelectCpu52MHz(aWasAsync);
			break;
		case ECpu104MHz:
			SelectCpu104MHz();
			break;
		case ECpu208MHz:
			SelectCpu208MHz(aWasAsync);
			break;
	}
}

__attribute__((section(".text.clock"), no_reorder, noinline))
static void WriteClockRegister(volatile TUint32& aRegister, TUint32 aValue) {
	aRegister = aValue;
}

typedef void (*TClockSwitch)(TPmb8876CpuLevel aLevel, TBool aWasAsync);
static TClockSwitch SwitchClock = SwitchCpuClock;
TClockWrite WriteClock = WriteClockRegister;

__attribute__((section(".text.clock"), no_reorder))
void Pmb8876ClockInit() {
#ifdef __arm__
	const TUint8* code = reinterpret_cast<const TUint8*>(&SwitchCpuClock);
	TInt size = reinterpret_cast<const TUint8*>(&Pmb8876ClockInit) - code;
	TInt writer = reinterpret_cast<const TUint8*>(&WriteClockRegister) - code;
	if (size <= 0 || TUint(size) > KHwLinSeparation || writer <= 0 || writer >= size)
		Kern::Fault("ClockCode", size);
	memcpy(reinterpret_cast<TAny*>(KHwClockPage), code, size);
	Cache::IMB_Range(KHwClockPage, size);
	SwitchClock = reinterpret_cast<TClockSwitch>(KHwClockPage);
	WriteClock = reinterpret_cast<TClockWrite>(KHwClockPage + writer);
#endif
	WriteClock(CGU_CON0, KCguPhaseConfig);
	// EL71 v45 A054E9E4 selects the 26 MHz oscillator. SCCU uses FPI2 / 2 for its 13 MHz reference.
	WriteClock(CGU_CON1, CGU_CON1 & ~(CGU_CON1_FPI2_OSC_DISABLE | CGU_CON1_FPI2_CLKSEL | CGU_CON1_FPI2_CLKDIV));
	KernelNanoWait = Kern::SetNanoWaitHandler(NanoWait);
	CpuLoad.last_tick_us = STM_TIM0;
}

void Pmb8876ClockIdle(TUint32 aMeasuredUs, TInt aFrames) {
	CpuLoad.record_idle(aMeasuredUs, aFrames * KMsTickPeriod);
}

static TPmb8876CpuLevel CpuFloor;
static TPmb8876CpuLevel LoadTarget = ECpu104MHz;

static void ApplyCpuLevel() {
	TPmb8876CpuLevel level = CpuFloor > LoadTarget ? CpuFloor : LoadTarget;
	TPmb8876CpuLevel previous = CpuLevel;
	if (level == previous)
		return;
	SwitchClock(level, previous != ECpu104MHz);
	CpuLevel = level;
	Governor = TCpuGovernor();
	CpuLoad.last_tick_us = STM_TIM0;
	CpuLoad.idle_us = 0;
}

void Pmb8876CpuFloor(TInt aLevel) {
	CpuFloor = static_cast<TPmb8876CpuLevel>(aLevel);
	ApplyCpuLevel();
}

void Pmb8876ClockTick() {
	TInt irq = NKern::DisableAllInterrupts();
	TUint32 now = STM_TIM0;
	TUint32 elapsed = now - CpuLoad.last_tick_us;
	CpuLoad.last_tick_us = now;
	TPmb8876CpuLevel target = Governor.Sample(CpuLevel, elapsed, elapsed - CpuLoad.idle_us, LoadTarget);
	if (target != ECpu208MHz || CpuLevel == ECpu208MHz || !((CGU_CON0 ^ KCguPhaseConfig) & CGU_CON0_PHASE2_CONFIG))
		LoadTarget = target;
	CpuLoad.idle_us = 0;
	ApplyCpuLevel();
	NKern::RestoreInterrupts(irq);
}

EXPORT_C TUint Pmb8876Assp::CpuClockInKHz() {
	return KCpuLevelHz[CpuLevel] / 1000;
}
