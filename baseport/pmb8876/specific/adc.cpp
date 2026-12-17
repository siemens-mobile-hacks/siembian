#include "pmb8876_priv.h"

// The measurement ADC, powered and clocked as the phone firmware does it; conversions are single shots, polled
const TUint32 KAdcClcRmc = 1;
const TUint32 KAdcClkK = 4;
const TUint32 KAdcClkL = 13;
const TInt KBandgapDelayNs = 150000;
const TInt KAdcPowerUpNs = 40000;
const TInt KAdcSettleNs = 40000;
const TInt KAdcPollNs = 1000;
const TInt KAdcPollLimit = 1000;
const TUint32 KAdcSampleMask = 0xFFF;

static NFastMutex AdcLock;

void Pmb8876AdcInit() {
	ADC_CLC = (KAdcClcRmc << MOD_CLC_RMC_SHIFT) | MOD_CLC_EDIS;
	ADC_ANA_CTRL |= ADC_ANA_CTRL_BG_PWUP;
	Kern::NanoWait(KBandgapDelayNs);
	ADC_CLK = (KAdcClkL << ADC_CLK_L_SHIFT) | (KAdcClkK << ADC_CLK_K_SHIFT);
	ADC_CTRL = ADC_CTRL_ADCON;
	Kern::NanoWait(KAdcPowerUpNs);
}

static TInt Convert(const TAdcStep& aStep) {
	TUint32 control = ADC_CTRL;
	ADC_CTRL = control | ADC_CTRL_BUFSIZE_2;
	ADC_CTRL = control;
	ADC_CTRL = (control & ~(ADC_CTRL_MX | ADC_CTRL_INV | ADC_CTRL_TC)) | aStep.iControl;
	if (aStep.iSettleNs > 0)
		Kern::NanoWait(aStep.iSettleNs);
	if (!aStep.iSample)
		return KErrNone;

	Kern::NanoWait(KAdcSettleNs);
	ADC_CTRL |= ADC_CTRL_START;
	for (TInt i = 0; i < KAdcPollLimit; ++i) {
		TUint32 status = ADC_STAT;
		if (!(status & ADC_STAT_BUSY)) {
			*aStep.iSample = ADC_DATA(0) & KAdcSampleMask;
			return KErrNone;
		}
		Kern::NanoWait(KAdcPollNs);
	}
	return KErrTimedOut;
}

EXPORT_C TInt Pmb8876Assp::MeasureAdcSequence(const TAdcStep* aSteps, TInt aCount) {
	NKern::FMWait(&AdcLock);
	ADC_CTRL = ADC_CTRL_ADCON | ADC_CTRL_ENSTOP;
	TInt r = KErrNone;
	TInt i = 0;
	for (; i < aCount; ++i) {
		r = Convert(aSteps[i]);
		if (r != KErrNone)
			break;
	}
	ADC_CTRL = ADC_CTRL_ADCON | ADC_CTRL_ENTRIG | ADC_CTRL_BUFSIZE_8;
	NKern::FMSignal(&AdcLock);
	if (r != KErrNone)
		Kern::Printf("ADC: conversion failed at step %d, control %04x, error %d", i, aSteps[i].iControl, r);
	return r;
}

EXPORT_C TInt Pmb8876Assp::MeasureAdc(TUint32 aControl, TInt aSettleNs) {
	TInt sample;
	TAdcStep step = { aControl, aSettleNs, &sample };
	TInt r = MeasureAdcSequence(&step, 1);
	return r == KErrNone ? sample : r;
}
