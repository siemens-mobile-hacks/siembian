#include <kernel/kern_priv.h>
#include <pmb8876_assp.h>

static const char* const Names[] = {
	"-", "OSC", "32K", "PLL_CORE", "PLL", "P1", "P2", "P3", "P4",
	"AHB", "ARM", "EBU", "FSYS", "FPI1", "FPI2", "AHB_PER", "MS",
	"DSP", "DMA", "MMCI", "CLK48M", "CLKOUT2", "CLK32", "STM", "WDT",
	"SCCU_REF", "CLKOUT0", "CLKOUT1", "AFC32K", "RTC", "TPU", "SIM",
	"ADC", "I2C", "DIF", "USART0", "USART1", "MCLK"
};

__ASSERT_COMPILE(sizeof(Names) / sizeof(Names[0]) == EClockNodeCount);

static TInt CheckClocks(TClockNodeInfo* aTree) {
	RPmb8876Clock cam, output;
	TInt r = cam.Open(EClkCamif);
	if (r == KErrNone)
		r = output.Open(EClkOut2);
	if (r == KErrNone)
		r = cam.Enable();
	if (r == KErrNone)
		r = output.Enable(TClockRate::Exact(12000000));
	TInt count = EClockNodeCount;
	if (r == KErrNone)
		r = Pmb8876Assp::ClockSnapshot(aTree, count);
	output.Close();
	cam.Close();
	if (r != KErrNone)
		return r;

	for (TInt i = 1; i < count; ++i) {
		const TClockNodeInfo& n = aTree[i];
		Kern::Printf("CLK %s parent %s Hz %u users %u hold %d", Names[i], Names[n.iParent],
			n.iEffectiveHz, n.iUsers, n.iBootHold);
	}
	if (aTree[EClockPhase2].iUsers != 1 || aTree[EClockArm].iEffectiveHz != 208000000 || aTree[EClockEbu].iEffectiveHz != 104000000 ||
		aTree[EClockStm].iEffectiveHz != 1000000 || aTree[EClockAhbPer].iEffectiveHz != 52000000 ||
		aTree[EClockPhase4].iEffectiveHz != 96000000 || aTree[EClockOut2].iEffectiveHz != 12000000 ||
		aTree[EClockOut2].iUsers != 1)
		return KErrCorrupt;
	r = Pmb8876Assp::ClockSnapshot(aTree, count);
	if (r != KErrNone)
		return r;
	if (aTree[EClockOut2].iEffectiveHz || aTree[EClockPhase4].iUsers)
		return KErrCorrupt;
	return KErrNone;
}

DECLARE_STANDARD_EXTENSION() {
	TClockNodeInfo* tree = static_cast<TClockNodeInfo*>(Kern::Alloc(sizeof(TClockNodeInfo) * EClockNodeCount));
	if (!tree)
		return KErrNoMemory;
	TInt r = CheckClocks(tree);
	Kern::Free(tree);
	Kern::Printf("Clock test result %d", r);
	return r;
}
