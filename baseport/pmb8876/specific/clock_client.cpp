#include "pmb8876_priv.h"

class TClockLock {
public:
	TClockLock() : iIrq(NKern::DisableAllInterrupts()) {
	}
	~TClockLock() {
		NKern::RestoreInterrupts(iIrq);
	}
private:
	TInt iIrq;
};

struct TClockProfile {
	TClockNode iInput;
	TUint iHz;
	TUint iFloor;
	TClockSleepDepth iDepth;
};

static const TClockProfile KProfiles[] = {
	{ EClockAhbPer, 52000000, 208000000, EClockWfi },
	{ EClockOut2, 0, 0, EClockLight },
	{ EClockAhbPer, 52000000, 104000000, EClockLight },
	{ EClockMmciInput, 26000000, 104000000, EClockLight },
	{ EClockMmciInput, 26000000, 104000000, EClockLight },
	{ EClock48M, 48000000, 104000000, EClockLight },
	{ EClock32K, 32768, 0, EClockStandby },
	{ EClockDspInput, 138666666, 0, EClockStandby },
	{ EClockDmaInput, 104000000, 0, EClockStandby },
	{ EClockAhbPer, 52000000, 0, EClockLight },
	{ EClockFpi1, 52000000, 104000000, EClockLight },
	{ EClockFpi1, 52000000, 104000000, EClockLight },
	{ EClockFpi1, 52000000, 104000000, EClockLight },
	{ EClockFpi1, 52000000, 104000000, EClockLight },
	{ EClockArm, 0, 0, EClockStandby }
};

__ASSERT_COMPILE(sizeof(KProfiles) / sizeof(KProfiles[0]) == EClkCount);

static TUint Users[EClkCount];
static TUint Floors[3];
static TUint Depths[3];
static TUint OutputHz;
static TUint BootPhase1;
static TUint BootPhase4;
static TBool Boot32K;

TClockSleepDepth Pmb8876ClockSleepDepth() {
	if (Depths[EClockWfi])
		return EClockWfi;
	return Depths[EClockLight] ? EClockLight : EClockStandby;
}

EXPORT_C TInt RPmb8876IdleConstraint::SetMaxDepth(TClockSleepDepth aDepth) {
	if (TUint(aDepth) > EClockStandby)
		return KErrArgument;
	TClockLock lock;
	if (iDepth != EClockStandby)
		--Depths[iDepth];
	iDepth = aDepth;
	if (aDepth != EClockStandby)
		++Depths[aDepth];
	return KErrNone;
}

EXPORT_C void RPmb8876IdleConstraint::Clear() {
	SetMaxDepth(EClockStandby);
}

EXPORT_C TInt RPmb8876Clock::Open(TPmb8876ClockId aId) {
	if (TUint(aId) >= EClkCount)
		return KErrArgument;
	TClockLock lock;
	if (iId != EClkCount)
		return KErrInUse;
	iId = aId;
	return KErrNone;
}

static const TUint KOutputRates[] = { 12000000, 24000000, 48000000, 96000000 };
static const TUint KCpuRates[] = { 52000000, 104000000, 208000000 };

TInt RPmb8876Clock::Resolve(const TClockRate& aRate, TUint& aHz) const {
	if (iId == EClkCount)
		return KErrNotReady;
	if (aRate.iKind == TClockRate::EDefault) {
		if (!KProfiles[iId].iHz)
			return KErrArgument;
		aHz = KProfiles[iId].iHz;
		return KErrNone;
	}
	if (!aRate.iMin || aRate.iMin > aRate.iPreferred || aRate.iPreferred > aRate.iMax)
		return KErrArgument;
	if (iId == EClkCpu && aRate.iKind != TClockRate::EMinimum)
		return KErrArgument;

	const TUint* rates = &KProfiles[iId].iHz;
	TInt count = 1;
	if (iId == EClkOut2) {
		rates = KOutputRates;
		count = 4;
	} else if (iId == EClkCpu) {
		rates = KCpuRates;
		count = 3;
	}
	TUint best = 0;
	TUint distance = ~0u;
	for (TInt i = 0; i < count; ++i) {
		TUint hz = rates[i];
		if (hz < aRate.iMin || hz > aRate.iMax)
			continue;
		TUint delta = hz > aRate.iPreferred ? hz - aRate.iPreferred : aRate.iPreferred - hz;
		if (delta < distance) {
			distance = delta;
			best = hz;
		}
	}
	if (!best)
		return KErrNotSupported;
	if (iId == EClkOut2 && Users[iId] > TUint(iHz != 0)) {
		if (OutputHz < aRate.iMin || OutputHz > aRate.iMax)
			return KErrInUse;
		best = OutputHz;
	}
	aHz = best;
	return KErrNone;
}

EXPORT_C TInt RPmb8876Clock::RoundRate(const TClockRate& aRate, TUint& aHz) const {
	TClockLock lock;
	return Resolve(aRate, aHz);
}

static void Vote(TUint aOld, TUint aNew) {
	if (aOld == aNew)
		return;
	for (TInt i = 0; i < 3; ++i) {
		if (KCpuRates[i] == aOld)
			--Floors[i];
		if (KCpuRates[i] == aNew)
			++Floors[i];
	}
	Pmb8876CpuFloor(Floors[2] ? 2 : Floors[1] ? 1 : 0);
}

const TUint KPhase4 = CGU_OSC_PHASE4_POWER_UP | CGU_OSC_PHASE4_BYPASS_N;
const TUint KPhase1 = CGU_OSC_PHASE1_POWER_UP | CGU_OSC_PHASE1_BYPASS_N;

static void ReleasePhase4() {
	if (!Users[EClkUsb] && !Users[EClkOut2])
		WriteClock(CGU_OSC, (CGU_OSC & ~KPhase4) | BootPhase4);
}

static TInt StartPhase(TUint aMask) {
	TUint before = CGU_OSC;
	if ((before & aMask) != aMask) {
		WriteClock(CGU_OSC, before | aMask);
		Kern::NanoWait(1000);
	}
	if ((CGU_STAT & CGU_STAT_LOCK) && (CGU_OSC & aMask) == aMask)
		return KErrNone;
	WriteClock(CGU_OSC, before);
	return KErrTimedOut;
}

static TInt Connect(TPmb8876ClockId aId, TUint aHz) {
	if (aId == EClkUsb || aId == EClkOut2) {
		if (!Users[EClkUsb] && !Users[EClkOut2])
			BootPhase4 = CGU_OSC & KPhase4;
		TInt r = StartPhase(KPhase4);
		if (r != KErrNone)
			return r;
	}
	switch (aId) {
		case EClkOut2: {
			TUint div = aHz == 12000000 ? 3 : aHz == 24000000 ? 2 : aHz == 48000000 ? 1 : 0;
			WriteClock(CGU_CON3, CGU_CON3 & ~CGU_CON3_CLKOUT2_EN);
			WriteClock(CGU_CON3, (CGU_CON3 & ~CGU_CON3_CLKOUT2_CLKDIV) |
				(div << CGU_CON3_CLKOUT2_CLKDIV_SHIFT) | CGU_CON3_CLKOUT2_EN);
			OutputHz = aHz;
			break;
		}
		case EClkUsb:
			WriteClock(CGU_CON3, (CGU_CON3 & ~CGU_CON3_CLK48M_CLKDIV) | CGU_CON3_CLK48M_CLKDIV_DIV2);
			WriteClock(CGU_CON2, (CGU_CON2 & ~CGU_CON2_CLK48M_CLKSEL) | CGU_CON2_CLK48M_CLKSEL_PHASE4);
			break;
		case EClk32K:
			Boot32K = (CGU_CON2 & CGU_CON2_CLK32K_EN) != 0;
			WriteClock(CGU_CON2, CGU_CON2 | CGU_CON2_CLK32K_EN);
			break;
		case EClkDsp: {
			BootPhase1 = CGU_OSC & KPhase1;
			TInt r = StartPhase(KPhase1);
			if (r != KErrNone)
				return r;
			WriteClock(CGU_CON2, (CGU_CON2 & ~(CGU_CON2_DSP_CLKSEL | CGU_CON2_MS_CLKSEL)) |
				CGU_CON2_DSP_CLKSEL_PHASE1 | CGU_CON2_MS_CLKSEL_PLL);
			break;
		}
		default:
			break;
	}
	return KErrNone;
}

static void Disconnect(TPmb8876ClockId aId) {
	switch (aId) {
		case EClkOut2:
			WriteClock(CGU_CON3, CGU_CON3 & ~(CGU_CON3_CLKOUT2_EN | CGU_CON3_CLKOUT2_CLKDIV));
			OutputHz = 0;
			ReleasePhase4();
			break;
		case EClkUsb:
			WriteClock(CGU_CON2, (CGU_CON2 & ~CGU_CON2_CLK48M_CLKSEL) | CGU_CON2_CLK48M_CLKSEL_DISABLE);
			ReleasePhase4();
			break;
		case EClk32K:
			if (!Boot32K)
				WriteClock(CGU_CON2, CGU_CON2 & ~CGU_CON2_CLK32K_EN);
			break;
		case EClkDsp:
			WriteClock(CGU_CON2, (CGU_CON2 & ~(CGU_CON2_DSP_CLKSEL | CGU_CON2_MS_CLKSEL)) |
				CGU_CON2_DSP_CLKSEL_DISABLE | CGU_CON2_MS_CLKSEL_DISABLE_01);
			WriteClock(CGU_OSC, (CGU_OSC & ~KPhase1) | BootPhase1);
			break;
		default:
			break;
	}
}

static TInt CheckSource(TPmb8876ClockId aId, TUint aHz) {
	if (aId == EClk32K)
		return KErrNone;
	if (!(CGU_STAT & CGU_STAT_LOCK))
		return KErrTimedOut;
	const TUint pll = CGU_OSC_PLL_POWER_UP | CGU_OSC_PLL_BYPASS_N | (3u << CGU_OSC_NDIV_SHIFT);
	if ((CGU_OSC & (CGU_OSC_PLL_POWER_UP | CGU_OSC_PLL_BYPASS_N | CGU_OSC_NDIV | CGU_OSC_MDIV)) != pll)
		return KErrNotReady;

	TClockNode input = KProfiles[aId].iInput;
	if (input == EClockFpi1 || aId == EClkUsb) {
		if ((CGU_CON1 & (CGU_CON1_FPI1_CLKSEL | CGU_CON1_FPI1_CLKDIV)) != CGU_CON1_FPI1_CLKSEL_PLL_DIV_2)
			return KErrNotReady;
	}
	if (input == EClockAhbPer || input == EClockMmciInput) {
		if ((CGU_CON3 & (CGU_CON3_AHB_PER_CLKSEL | CGU_CON3_AHB_PER_CLKDIV)) != CGU_CON3_AHB_PER_CLKSEL_PLL_DIV_2)
			return KErrNotReady;
	}
	if (input == EClockMmciInput && (CGU_CON3 & (CGU_CON3_MMCI_CLKSEL | CGU_CON3_MMCI_CLKDIV)))
		return KErrNotReady;
	if (input == EClockDmaInput && (CGU_CON3 & CGU_CON3_DMA_CLK_DISABLE))
		return KErrNotReady;
	TUint phases = 0;
	if (aId == EClkOut2 || aId == EClkUsb)
		phases |= CGU_CON0_PHASE4_CONFIG;
	if (aId == EClkDsp)
		phases |= CGU_CON0_PHASE1_CONFIG;
	TUint floor = aId == EClkCpu ? aHz : KProfiles[aId].iFloor;
	if (floor == 208000000)
		phases |= CGU_CON0_PHASE2_CONFIG;
	if (phases && ((CGU_CON0 ^ KCguPhaseConfig) & phases))
		return KErrNotReady;
	return KErrNone;
}

TInt RPmb8876Clock::Change(const TClockRate& aRate, TBool aReplace) {
	TClockLock lock;
	if (aReplace && !iHz)
		return KErrNotReady;
	TUint hz;
	TInt r = Resolve(aRate, hz);
	if (r != KErrNone)
		return r;
	if (iHz && hz != iHz && !aReplace) {
		if (iId != EClkOut2 || iHz < aRate.iMin || iHz > aRate.iMax)
			return KErrInUse;
		hz = iHz;
	}
	r = CheckSource(iId, hz);
	if (r != KErrNone || hz == iHz)
		return r;
	const TClockProfile& profile = KProfiles[iId];
	if (iId == EClkCpu) {
		Vote(iHz, hz);
	} else if (!Users[iId] || iHz) {
		Vote(0, profile.iFloor);
		r = Connect(iId, hz);
		if (r != KErrNone) {
			Vote(profile.iFloor, 0);
			return r;
		}
	}
	if (!iHz) {
		++Users[iId];
		++Depths[profile.iDepth];
	}
	iHz = hz;
	return KErrNone;
}

EXPORT_C TInt RPmb8876Clock::Enable(const TClockRate& aRate) {
	return Change(aRate, EFalse);
}

EXPORT_C TInt RPmb8876Clock::SetRate(const TClockRate& aRate) {
	return Change(aRate, ETrue);
}

EXPORT_C TInt RPmb8876Clock::Rate(TUint& aHz) const {
	TClockLock lock;
	if (!iHz)
		return KErrNotReady;
	aHz = iId == EClkCpu ? Pmb8876Assp::CpuClockInKHz() * 1000 : iHz;
	return KErrNone;
}

EXPORT_C TBool RPmb8876Clock::IsEnabled() const {
	TClockLock lock;
	return iHz != 0;
}

EXPORT_C void RPmb8876Clock::Disable() {
	TClockLock lock;
	if (!iHz)
		return;
	const TClockProfile& profile = KProfiles[iId];
	--Depths[profile.iDepth];
	--Users[iId];
	if (iId == EClkCpu) {
		Vote(iHz, 0);
	} else if (!Users[iId]) {
		Disconnect(iId);
		Vote(profile.iFloor, 0);
	}
	iHz = 0;
}

EXPORT_C void RPmb8876Clock::Close() {
	TClockLock lock;
	Disable();
	iId = EClkCount;
}

static void Node(TClockNodeInfo* aTree, TClockNode aId, TClockNode aParent,
	TUint aDiv = 1, TUint aMul = 1, TBool aOn = ETrue) {
	TClockNodeInfo& n = aTree[aId];
	n.iId = aId;
	n.iParent = aParent;
	n.iDivisor = aDiv;
	n.iMultiplier = aMul;
	const TClockNodeInfo& parent = aTree[aParent];
	n.iConfiguredHz = aDiv ? TUint(TUint64(parent.iConfiguredHz) * aMul / aDiv) : 0;
	n.iEffectiveHz = aOn && parent.iEffectiveHz ? n.iConfiguredHz : 0;
}

static void Peripheral(TClockNodeInfo* aTree, TClockNode aId, TUint aReg) {
	static const TClockNode sources[] = { EClockXo, EClockCrystal, EClockPll, EClockNone };
	TClockNode parent = sources[aReg & 3];
	Node(aTree, aId, parent, parent == EClockPll ? 2u << ((aReg >> 4) & 3) : 1);
}

static void Module(TClockNodeInfo* aTree, TClockNode aId, TClockNode aParent, TUint aClc) {
	TUint rmc = (aClc & MOD_CLC_RMC) >> MOD_CLC_RMC_SHIFT;
	if (aId == EClockMclk && rmc && rmc != 4 && rmc != 5)
		rmc = 8;
	Node(aTree, aId, aParent, rmc, 1, !(aClc & MOD_CLC_DISR));
}

EXPORT_C TInt Pmb8876Assp::ClockSnapshot(TClockNodeInfo* aNodes, TInt& aCount) {
	TInt capacity = aCount;
	aCount = EClockNodeCount;
	if (capacity < aCount)
		return KErrOverflow;
	if (!aNodes)
		return KErrArgument;
	TUint osc, stat, con0, con1, con2, con3, stm, scu;
	TUint owners[EClkCount];
	TUint tpu, sim, adc, i2c, dif, uart0, uart1, mmciClc;
	TBool held32, held1, held4;
	{
		TClockLock lock;
		osc = CGU_OSC;
		stat = CGU_STAT;
		con0 = CGU_CON0;
		con1 = CGU_CON1;
		con2 = CGU_CON2;
		con3 = CGU_CON3;
		stm = STM_CLC;
		scu = SCU_CLC;
		tpu = TPU_CLC;
		sim = SIM_CLC;
		adc = ADC_CLC;
		i2c = I2C_CLC;
		dif = DIF_CLC;
		uart0 = USART_CLC(USART0);
		uart1 = USART_CLC(KHwBaseUsart1);
		mmciClc = MMCI_CLC;
		held32 = Users[EClk32K] ? Boot32K : (con2 & CGU_CON2_CLK32K_EN) != 0;
		held1 = ((Users[EClkDsp] ? BootPhase1 : osc) & CGU_OSC_PHASE1_POWER_UP) != 0;
		held4 = ((Users[EClkUsb] || Users[EClkOut2] ? BootPhase4 : osc) & CGU_OSC_PHASE4_POWER_UP) != 0;
		for (TInt i = 0; i < EClkCount; ++i)
			owners[i] = Users[i];
	}
	for (TInt i = 0; i < aCount; ++i)
		aNodes[i] = TClockNodeInfo();
	Node(aNodes, EClockXo, EClockNone);
	Node(aNodes, EClockCrystal, EClockNone);
	aNodes[EClockXo].iConfiguredHz = aNodes[EClockXo].iEffectiveHz = 26000000;
	aNodes[EClockCrystal].iConfiguredHz = aNodes[EClockCrystal].iEffectiveHz = 32768;
	Node(aNodes, EClockPllCore, EClockXo, ((osc >> 24) & 15) + 1, ((osc >> 16) & 63) + 1,
		(osc & CGU_OSC_PLL_POWER_UP) && (stat & CGU_STAT_LOCK));
	Node(aNodes, EClockPll, (osc & CGU_OSC_PLL_BYPASS_N) ? EClockPllCore : EClockXo);
	for (TInt i = 0; i < 4; ++i) {
		TClockNode phase = static_cast<TClockNode>(EClockPhase1 + i);
		TUint k1 = (con0 >> (8 * i + 3)) & 15;
		TUint k2 = (con0 >> (8 * i)) & 7;
		if (osc & (0x200u << i)) {
			Node(aNodes, phase, EClockPllCore, k1 && k2 < 6 ? 6 * k1 + k2 : 0, 12, osc & (2u << i));
		} else {
			Node(aNodes, phase, EClockPll);
		}
	}
	static const TClockNode bus[] = {
		EClockXo, EClockNone, EClockPll, EClockPhase1, EClockPhase2, EClockPhase3, EClockPhase4, EClockAhb
	};
	TUint ahb = (con1 >> 20) & 7;
	Node(aNodes, EClockAhb, ahb == 7 ? EClockNone : bus[ahb]);
	Node(aNodes, EClockArm, EClockAhb, (con2 & CGU_CON2_CPU_DIV_EN) ? ((con2 >> 8) & 3) + 1 : 1);
	Node(aNodes, EClockEbu, bus[(con2 >> 4) & 7]);
	TUint sys = (con1 >> 16) & 3;
	Node(aNodes, EClockFsys, sys == 2 ? EClockPll : sys == 0 ? EClockXo : EClockNone, sys == 2 ? 2 : 1);
	Peripheral(aNodes, EClockFpi1, con1);
	Peripheral(aNodes, EClockAhbPer, con3);
	TBool pll = (con1 & CGU_CON1_FPI2_CLKSEL) != 0;
	Node(aNodes, EClockFpi2, pll ? EClockPll : EClockXo, pll ? 2u << ((con1 >> 28) & 3) : 1,
		pll || !(con1 & CGU_CON1_FPI2_OSC_DISABLE));
	TUint ms = (con2 >> 28) & 3;
	Node(aNodes, EClockMs, ms == 3 ? EClockNone : bus[ms]);
	Node(aNodes, EClockDspInput, (con2 & 7) <= 3 ? bus[con2 & 7] : EClockNone);
	Node(aNodes, EClockDmaInput, EClockPll, 1, 1, !(con3 & CGU_CON3_DMA_CLK_DISABLE));
	static const TClockNode mmci[] = { EClockXo, EClockCrystal, EClockPhase4, EClockNone };
	Node(aNodes, EClockMmciInput, mmci[(con3 >> 8) & 3], 1u << ((con3 >> 12) & 3));
	TUint usb = (con2 >> 14) & 3;
	Node(aNodes, EClock48M, usb == 2 ? EClockPhase4 : usb == 0 ? EClockXo : EClockNone, 1u << ((con3 >> 24) & 3));
	Node(aNodes, EClockOut2, EClockPhase4, 1u << ((con3 >> 20) & 3), 1, con3 & CGU_CON3_CLKOUT2_EN);
	Node(aNodes, EClock32K, EClockCrystal, 1, 1, con2 & CGU_CON2_CLK32K_EN);
	Node(aNodes, EClockStm, EClockFpi2, ((stm >> 8) & 255) + (pll ? (stm >> 16) & 255 : 0), 1, !(stm & MOD_CLC_DISR));
	Node(aNodes, EClockWdt, EClockFpi2, 16384);
	Node(aNodes, EClockSccuRef, EClockFpi2, (scu >> 8) & 255);
	Node(aNodes, EClockOut0, EClockXo, 1u << ((con2 >> 17) & 3), 1, con2 & CGU_CON2_CLKOUT0_EN);
	Node(aNodes, EClockOut1, EClockXo, 1u << ((con2 >> 21) & 3), 1, con2 & CGU_CON2_CLKOUT1_EN);
	Node(aNodes, EClockAfc32K, EClockCrystal, 1, 1, con2 & CGU_CON2_AFC32K_EN);
	Node(aNodes, EClockRtcInput, EClockCrystal);
	Module(aNodes, EClockTpuModule, EClockFsys, tpu);
	Module(aNodes, EClockSimModule, EClockFpi1, sim);
	Module(aNodes, EClockAdcModule, EClockFpi2, adc);
	Module(aNodes, EClockI2cModule, EClockAhbPer, i2c);
	Module(aNodes, EClockDifModule, EClockAhbPer, dif);
	Module(aNodes, EClockUart0Module, EClockFpi1, uart0);
	Module(aNodes, EClockUart1Module, EClockFpi1, uart1);
	Module(aNodes, EClockMclk, EClockMmciInput, mmciClc);

	for (TInt i = 0; i < EClkCount; ++i) {
		aNodes[KProfiles[i].iInput].iUsers += owners[i];
		if (KProfiles[i].iFloor)
			aNodes[EClockArm].iUsers += owners[i];
	}
	aNodes[EClockFpi1].iUsers += owners[EClkUsb];
	aNodes[EClockAhbPer].iUsers += owners[EClkMmc] + owners[EClkUsif];
	aNodes[EClockMs].iUsers = owners[EClkDsp];
	aNodes[EClockSimModule].iUsers = owners[EClkSim];
	aNodes[EClockI2cModule].iUsers = owners[EClkI2c];
	aNodes[EClockDifModule].iUsers = owners[EClkDif];
	aNodes[EClockUart0Module].iUsers = owners[EClkUsart0];
	aNodes[EClockUart1Module].iUsers = owners[EClkUsart1];
	aNodes[EClockMclk].iUsers = owners[EClkMmc];
	// Each managed child holds its selected parent once. Local CLC rows
	// already share an owner with the corresponding module input.
	for (TInt i = EClock32K; i > EClockCrystal; --i) {
		const TClockNodeInfo& child = aNodes[i];
		if (child.iUsers && child.iParent != EClockNone)
			++aNodes[child.iParent].iUsers;
	}
	aNodes[EClock32K].iBootHold = held32;
	aNodes[EClockPhase1].iBootHold = held1;
	aNodes[EClockPhase4].iBootHold = held4;
	aNodes[EClockFpi1].iBootHold = ETrue;
	aNodes[EClockAhbPer].iBootHold = ETrue;
	aNodes[EClockDmaInput].iBootHold = ETrue;
	aNodes[EClockMmciInput].iBootHold = ETrue;
	return KErrNone;
}
