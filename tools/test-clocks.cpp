#include <cassert>
#include <cstdint>
#include <cstdio>

typedef int TInt;
typedef int TBool;
typedef unsigned TUint;
typedef uint32_t TUint32;
typedef uint64_t TUint64;

const TInt KErrNone = 0;
const TInt KErrNotSupported = -5;
const TInt KErrArgument = -6;
const TInt KErrInUse = -14;
const TInt KErrNotReady = -18;
const TInt KErrOverflow = -22;
const TInt KErrTimedOut = -33;
const TBool ETrue = true;
const TBool EFalse = false;

#define __PMB8876_PRIV_H__
#define __PMB887X_H__
#define IMPORT_C
#define EXPORT_C
#define __ASSERT_COMPILE(x) static_assert(x, #x)
#include <pmb8876_clock_client.h>
#include <bitops.h>
#include <pmb8876_regs.h>
#undef GENMASK
#define GENMASK(h, l) ((~0u << (l)) & (~0u >> (31 - (h))))

const TUint KHwBaseUsart1 = USART1;
static TUint Registers[256][128];
static TUint& Register(TUint aAddress) {
	TUint& value = Registers[(aAddress >> 20) & 255][(aAddress & 511) / 4];
	if (aAddress == STM_BASE + 0x10)
		++value;
	if (aAddress == 0xf4400040 || aAddress == 0xf4400044)
		value |= 0x10;
	return value;
}
#define MMIO32(addr) Register(addr)

namespace NKern {
	static TInt Mask;
	TInt DisableAllInterrupts() {
		return Mask++;
	}
	void RestoreInterrupts(TInt aMask) {
		assert(--Mask == aMask);
	}
}

typedef void (*TClockWrite)(volatile TUint32&, TUint32);
typedef void (*TNanoWaitHandler)(TUint);
const TInt KMsTickPeriod = 4615;
namespace Kern {
	void Wait(TUint) {
	}
	TNanoWaitHandler SetNanoWaitHandler(TNanoWaitHandler) {
		return Wait;
	}
	bool LoseLock;
	void NanoWait(TInt) {
		if (LoseLock)
			CGU_STAT = 0;
	}
}

class Pmb8876Assp {
public:
	static TInt ClockSnapshot(TClockNodeInfo*, TInt&);
	static TUint CpuClockInKHz();
};

#include "../baseport/pmb8876/specific/clock.cpp"
#include "../baseport/pmb8876/specific/clock_client.cpp"

static TUint ArmHz() {
	TClockNodeInfo nodes[EClockNodeCount];
	TInt n = EClockNodeCount;
	assert(Pmb8876Assp::ClockSnapshot(nodes, n) == 0);
	assert(nodes[EClockEbu].iEffectiveHz == 104000000);
	assert(nodes[EClockStm].iEffectiveHz == 1000000);
	return nodes[EClockArm].iEffectiveHz;
}

static void CheckTree() {
	TClockNodeInfo nodes[EClockNodeCount];
	TInt n = 0;
	assert(Pmb8876Assp::ClockSnapshot(NULL, n) == KErrOverflow);
	assert(n == EClockNodeCount);
	assert(Pmb8876Assp::ClockSnapshot(nodes, n) == 0);
	assert(nodes[EClockArm].iEffectiveHz == 104000000);
	assert(nodes[EClockEbu].iEffectiveHz == 104000000);
	assert(nodes[EClockStm].iEffectiveHz == 1000000);
	assert(nodes[EClockMmciInput].iEffectiveHz == 26000000);
	assert(nodes[EClockMclk].iEffectiveHz == 3250000);
	assert(nodes[EClockI2cModule].iEffectiveHz == 13000000);
	assert(nodes[EClockOut2].iEffectiveHz == 0);
	CGU_CON1 = 0x00220002;
	SCU_CLC = 0x200;
	assert(Pmb8876Assp::ClockSnapshot(nodes, n) == 0);
	assert(nodes[EClockStm].iEffectiveHz == 1000000);
	assert(nodes[EClockSccuRef].iEffectiveHz == 13000000);
	CGU_OSC |= 0x606;
	CGU_CON1 = 0x00420002;
	assert(Pmb8876Assp::ClockSnapshot(nodes, n) == 0);
	assert(nodes[EClockPhase1].iEffectiveHz == 138666666);
	assert(nodes[EClockArm].iEffectiveHz == 208000000);
	assert(nodes[EClockEbu].iEffectiveHz == 104000000);
	CGU_CON1 = 0x00220002;
	CGU_OSC &= ~0x606u;
}

static void CheckSharedPhase() {
	RPmb8876Clock a, b, usb;
	assert(a.Open(EClkOut2) == 0 && b.Open(EClkOut2) == 0 && usb.Open(EClkUsb) == 0);
	TUint hz;
	assert(a.RoundRate(TClockRate::Range(12000000, 18000000, 24000000), hz) == 0 && hz == 12000000);
	assert(a.Enable(TClockRate::Exact(13000000)) == KErrNotSupported);
	assert(a.Enable(TClockRate::Exact(12000000)) == 0);
	assert((CGU_OSC & 0x1010) == 0x1010 && CGU_CON3 == 0x310002);
	assert(b.Enable(TClockRate::Exact(24000000)) == KErrInUse);
	assert(b.Enable(TClockRate::Exact(12000000)) == 0);
	assert(a.SetRate(TClockRate::Exact(48000000)) == KErrInUse);
	assert(usb.Enable() == 0 && CGU_CON3 == 0x1310002);
	a.Close();
	assert(b.SetRate(TClockRate::Exact(48000000)) == 0);
	assert(CGU_CON3 == 0x1110002);
	usb.Disable();
	assert((CGU_OSC & 0x1010) == 0x1010);
	assert(b.Enable(TClockRate::Exact(48000000)) == 0);
	b.Disable();
	assert(!(CGU_OSC & 0x1010));
	assert(usb.Enable() == 0);
	assert(b.Enable(TClockRate::Exact(24000000)) == 0);
	b.Close();
	assert((CGU_CON2 & 0xc000) == 0x8000 && (CGU_OSC & 0x1010) == 0x1010);
	usb.Close();
	Kern::LoseLock = true;
	TUint before = CGU_CON3;
	assert(usb.Open(EClkUsb) == 0);
	assert(usb.Enable() == KErrTimedOut);
	assert(CGU_CON3 == before && !(CGU_OSC & 0x1010) && !usb.IsEnabled());
	Kern::LoseLock = false;
	CGU_STAT = 0x2000;
	assert(ArmHz() == 52000000 && Pmb8876ClockSleepDepth() == EClockStandby);
	usb.Close();
}

static void CheckRepeatedRange() {
	RPmb8876Clock first, second;
	assert(first.Open(EClkOut2) == 0 && second.Open(EClkOut2) == 0);
	TClockRate range = TClockRate::Range(12000000, 24000000, 48000000);
	assert(first.Enable(TClockRate::Exact(12000000)) == 0);
	assert(second.Enable(range) == 0);
	first.Close();
	assert(second.Enable(range) == 0);
	TUint hz;
	assert(second.Rate(hz) == 0 && hz == 12000000);
	assert(second.SetRate(range) == 0 && second.Rate(hz) == 0 && hz == 24000000);
	second.Close();
	assert(!(CGU_CON3 & CGU_CON3_CLKOUT2_EN));
}

static void CheckDspPhase() {
	RPmb8876Clock dsp;
	assert(dsp.Open(EClkDsp) == 0);
	CGU_OSC |= 0x202;
	TUint before = CGU_OSC;
	assert(dsp.Enable() == 0);
	TClockNodeInfo nodes[EClockNodeCount];
	TInt n = EClockNodeCount;
	assert(Pmb8876Assp::ClockSnapshot(nodes, n) == 0);
	assert(nodes[EClockDspInput].iEffectiveHz == 138666666 && nodes[EClockMs].iEffectiveHz == 104000000);
	dsp.Disable();
	assert(CGU_OSC == before && nodes[EClockPhase1].iBootHold);
	CGU_OSC &= ~0x202u;
	assert(dsp.Enable() == 0);
	dsp.Close();
	assert(!(CGU_OSC & 0x202));
}

static void CheckPhase2Config() {
	RPmb8876Clock cam, cpu;
	assert(cam.Open(EClkCamif) == 0 && cpu.Open(EClkCpu) == 0);
	CGU_CON0 = 0x1120100b;
	assert(cam.Enable() == KErrNotReady);
	assert(cpu.Enable(TClockRate::AtLeast(208000000)) == KErrNotReady);
	assert(ArmHz() == 52000000 && Pmb8876ClockSleepDepth() == EClockStandby);
	STM_TIM0 += 4615;
	Pmb8876ClockTick();
	assert(!(CGU_OSC & 0x404) && ArmHz() == 52000000);
	assert(cpu.Enable(TClockRate::AtLeast(104000000)) == 0);
	assert(ArmHz() == 104000000);
	CGU_CON0 = 0x1120080b;
	cam.Close();
	cpu.Close();
}

static void CheckOwners() {
	RPmb8876Clock cam, dif, cpu, peer;
	RPmb8876IdleConstraint idle;
	assert(cam.Open(EClkCamif) == 0 && dif.Open(EClkDif) == 0);
	assert(cpu.Open(EClkCpu) == 0 && peer.Open(EClkCpu) == 0);
	assert(cpu.Enable(TClockRate::AtLeast(60000000)) == 0);
	assert(peer.Enable(TClockRate::AtLeast(120000000)) == 0);
	assert(ArmHz() == 208000000);
	peer.Close();
	assert(ArmHz() == 104000000);
	assert(cam.Enable() == 0 && dif.Enable() == 0);
	TClockNodeInfo nodes[EClockNodeCount];
	TInt n = EClockNodeCount;
	assert(Pmb8876Assp::ClockSnapshot(nodes, n) == 0);
	assert(nodes[EClockArm].iUsers == 3 && nodes[EClockPhase2].iUsers == 1);
	assert(nodes[EClockAhbPer].iUsers == 2 && nodes[EClockPllCore].iUsers == 2);
	STM_TIM0 += 4615;
	Pmb8876ClockIdle(4615, 0);
	Pmb8876ClockTick();
	assert(idle.SetMaxDepth(EClockLight) == 0);
	cpu.Close();
	assert(ArmHz() == 208000000 && Pmb8876ClockSleepDepth() == EClockWfi);
	cam.Close();
	assert(ArmHz() == 104000000 && Pmb8876ClockSleepDepth() == EClockLight);
	idle.Clear();
	assert(Pmb8876ClockSleepDepth() == EClockLight);
	dif.Close();
	assert(ArmHz() == 52000000 && Pmb8876ClockSleepDepth() == EClockStandby);
}

static void CheckTransitions() {
	RPmb8876Clock cpu;
	assert(cpu.Open(EClkCpu) == 0 && cpu.Enable(TClockRate::AtLeast(52000000)) == 0);
	const TUint steps[] = { 104000000, 208000000, 52000000, 208000000, 104000000, 52000000 };
	for (TUint hz : steps) {
		assert(cpu.SetRate(TClockRate::AtLeast(hz)) == 0);
		assert(ArmHz() == hz);
		assert(bool(EBU_CON & EBU_CON_SDCMSEL) == (hz == 52000000));
		assert(bool(SCU_EBUCLC2 & 1) == (hz != 104000000));
	}
	cpu.Close();
}

static void CheckSerial() {
	RPmb8876Clock debug, transport, slow;
	assert(debug.Open(EClkUsart0) == 0 && transport.Open(EClkUsart1) == 0);
	assert(slow.Open(EClk32K) == 0);
	assert(transport.Enable() == 0 && !(CGU_CON2 & 0x1000000));
	assert(debug.Enable() == 0 && slow.Enable() == 0);
	transport.Close();
	assert(ArmHz() == 104000000 && (CGU_CON2 & 0x1000000));
	debug.Close();
	assert(ArmHz() == 52000000 && (CGU_CON2 & 0x1000000));
	slow.Close();
}

int main() {
	CGU_OSC = 0x30101;
	CGU_STAT = 0x2000;
	CGU_CON0 = 0x1120080b;
	CGU_CON1 = 0x02220002;
	CGU_CON2 = 0x10004127;
	CGU_CON3 = 2;
	STM_CLC = 0x1a1a00;
	MMCI_CLC = 0x100;
	I2C_CLC = 0x400;
	CheckTree();
	Pmb8876ClockInit();
	STM_TIM0 = 96000;
	Pmb8876ClockIdle(96000, 0);
	Pmb8876ClockTick();
	assert(ArmHz() == 52000000);
	CheckSharedPhase();
	CheckRepeatedRange();
	CheckDspPhase();
	CheckOwners();
	CheckTransitions();
	CheckSerial();
	RPmb8876Clock slow, fm;
	assert(slow.Open(EClk32K) == 0 && fm.Open(EClk32K) == 0);
	assert(slow.Enable() == 0 && fm.Enable() == 0);
	slow.Close();
	assert(CGU_CON2 & 0x1000000);
	fm.Close();
	assert(!(CGU_CON2 & 0x1000000));
	RPmb8876Clock card;
	assert(card.Open(EClkMmc) == 0);
	CGU_CON3 |= 0x200;
	assert(card.Enable() == KErrNotReady && ArmHz() == 52000000);
	card.Close();
	CheckPhase2Config();
	assert(!NKern::Mask);
	puts("PASS: clock tree, phase ownership, rollback, CPU votes and idle");
}
