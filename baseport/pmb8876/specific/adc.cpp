#include "pmb8876_priv.h"

// The measurement ADC, powered and clocked as the phone firmware does it; conversions are single shots, polled
const TUint32 KAdcClcRmc = 1;
const TUint32 KAdcClkK = 4;
const TUint32 KAdcClkL = 13;
const TInt KAdcPowerUpNs = 1000000;
const TInt KAdcPollNs = 1000;
const TInt KAdcPollLimit = 1000;
const TUint32 KAdcSampleMask = 0xFFF;

static NFastMutex AdcLock;

void Pmb8876AdcInit() {
	ADC_CLC = (KAdcClcRmc << MOD_CLC_RMC_SHIFT) | MOD_CLC_EDIS;
	ADC_ANA_CTRL |= ADC_ANA_CTRL_BG_PWUP;
	Kern::NanoWait(KAdcPowerUpNs);
	ADC_CLK = (KAdcClkL << ADC_CLK_L_SHIFT) | (KAdcClkK << ADC_CLK_K_SHIFT);
	ADC_CTRL = ADC_CTRL_ADCON;
	Kern::NanoWait(KAdcPowerUpNs);
}

// One sample with aControl giving the input (MX, INV) and the current source (TC), started aSettleNs after the input
// is selected
EXPORT_C TInt Pmb8876Assp::MeasureAdc(TUint32 aControl, TInt aSettleNs) {
	NKern::FMWait(&AdcLock);
	ADC_CTRL = ADC_CTRL_ADCON | ADC_CTRL_ENSTOP | aControl;
	if (aSettleNs > 0)
		Kern::NanoWait(aSettleNs);
	ADC_CTRL |= ADC_CTRL_START;
	TInt polls = 0;
	while ((ADC_STAT & ADC_STAT_READY) == 0 && polls < KAdcPollLimit) {
		Kern::NanoWait(KAdcPollNs);
		++polls;
	}
	TInt sample = (ADC_STAT & ADC_STAT_READY) ? (TInt) (ADC_DATA(0) & KAdcSampleMask) : KErrTimedOut;
	NKern::FMSignal(&AdcLock);
	return sample;
}
