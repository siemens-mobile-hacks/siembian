#ifndef PMB8876_CLOCK_CLIENT_H
#define PMB8876_CLOCK_CLIENT_H

enum TPmb8876ClockId {
	EClkCamif, EClkOut2, EClkDif, EClkMmc, EClkUsif, EClkUsb,
	EClk32K, EClkDsp, EClkDma, EClkI2c, EClkSim, EClkSsc,
	EClkUsart0, EClkUsart1, EClkCpu, EClkCount
};

enum TClockNode {
	EClockNone, EClockXo, EClockCrystal, EClockPllCore, EClockPll,
	EClockPhase1, EClockPhase2, EClockPhase3, EClockPhase4,
	EClockAhb, EClockArm, EClockEbu, EClockFsys, EClockFpi1, EClockFpi2,
	EClockAhbPer, EClockMs, EClockDspInput, EClockDmaInput, EClockMmciInput,
	EClock48M, EClockOut2, EClock32K, EClockStm, EClockWdt, EClockSccuRef,
	EClockOut0, EClockOut1, EClockAfc32K, EClockRtcInput,
	EClockTpuModule, EClockSimModule, EClockAdcModule, EClockI2cModule,
	EClockDifModule, EClockUart0Module, EClockUart1Module, EClockMclk,
	EClockNodeCount
};

enum TClockSleepDepth {
	EClockWfi, EClockLight, EClockStandby
};

struct TClockNodeInfo {
	TClockNode iId;
	TClockNode iParent;
	TUint iMultiplier;
	TUint iDivisor;
	TUint iConfiguredHz;
	TUint iEffectiveHz;
	TUint iUsers;
	TBool iBootHold;
};

class TClockRate {
public:
	static TClockRate Default() {
		return TClockRate(0, 0, 0, EDefault);
	}
	static TClockRate Exact(TUint aHz) {
		return TClockRate(aHz, aHz, aHz, ERange);
	}
	static TClockRate Range(TUint aMinHz, TUint aPreferredHz, TUint aMaxHz) {
		return TClockRate(aMinHz, aPreferredHz, aMaxHz, ERange);
	}
	static TClockRate AtLeast(TUint aHz) {
		return TClockRate(aHz, aHz, ~0u, EMinimum);
	}
private:
	friend class RPmb8876Clock;
	enum TKind { EDefault, ERange, EMinimum };
	TClockRate(TUint aMin, TUint aPreferred, TUint aMax, TKind aKind)
		: iMin(aMin), iPreferred(aPreferred), iMax(aMax), iKind(aKind) {
	}
	TUint iMin;
	TUint iPreferred;
	TUint iMax;
	TKind iKind;
};

class RPmb8876Clock {
public:
	RPmb8876Clock() : iId(EClkCount), iHz(0) {
	}
	IMPORT_C TInt Open(TPmb8876ClockId aId);
	IMPORT_C TInt RoundRate(const TClockRate& aRate, TUint& aHz) const;
	IMPORT_C TInt Enable(const TClockRate& aRate = TClockRate::Default());
	IMPORT_C TInt SetRate(const TClockRate& aRate);
	IMPORT_C TInt Rate(TUint& aHz) const;
	IMPORT_C TBool IsEnabled() const;
	IMPORT_C void Disable();
	IMPORT_C void Close();
private:
	RPmb8876Clock(const RPmb8876Clock&);
	RPmb8876Clock& operator=(const RPmb8876Clock&);
	TInt Resolve(const TClockRate& aRate, TUint& aHz) const;
	TInt Change(const TClockRate& aRate, TBool aReplace);
	TPmb8876ClockId iId;
	TUint iHz;
};

class RPmb8876IdleConstraint {
public:
	RPmb8876IdleConstraint() : iDepth(EClockStandby) {
	}
	IMPORT_C TInt SetMaxDepth(TClockSleepDepth aDepth);
	IMPORT_C void Clear();
private:
	RPmb8876IdleConstraint(const RPmb8876IdleConstraint&);
	RPmb8876IdleConstraint& operator=(const RPmb8876IdleConstraint&);
	TClockSleepDepth iDepth;
};

#endif
