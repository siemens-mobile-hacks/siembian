#include <kernel/kernel.h>
#include <pmb8876_assp.h>
#include <battery.h>
#include <siemens_eeprom.h>
#include <siemens_board.h>
#include "siemens_battery_tables.h"

// The battery as the phone firmware measures and gauges it without the radio transmitting (its AMC and PWCS
// drivers). Measurement: the ADC words of its channel table and a linear correction per channel from EELITE block 67;
// the temperature input is measured both ways round, and the mean of the two samples gives the preamplifier offset
// that corrects every sample. Gauge: the battery type by its BSI resistor, its capacity table against the idle
// reference voltage from EEFULL block 5093, the firmware voltage filter, a capacity that only falls while
// discharging, and the firmware remap to the shown percentage. The firmware waits 400 and 250 ticks of a timer of
// unknown rate after selecting a BSI current; 1 ms is assumed.
const TUint32 KAdcBatteryVoltage = 0x0002;
const TUint32 KAdcBatteryTemperature = 0x4018;
const TUint32 KAdcBsi = 0x4008;
const TUint32 KAdcBsiPrecharge = 0x7008;
const TUint32 KAdcBsiLowCurrent = 0x2008;
const TUint32 KAdcInverted = 0x0040;
const TInt KAdcMidpoint = 0x800;
const TInt KAdcOffsetLimit = 30;
const TInt KSamples = 8;
const TInt KBsiSettleNs = 1000000;
const TInt KBsiLowCurrentFromIndex = 20;
const TInt KBsiNoValue = 0xFFFE;

enum TCalibrationEntry {
	EEntryBatteryVoltage = 0,
	EEntryBsi = 2,
	EEntryBatteryTemperature = 4
};

const TInt KCalibrationBlock = 67;
const TInt KCalibrationBlockMaxSize = 512;
const TInt KCalibrationEntries = 12;
const TInt KV1RecordCountOffset = 6;
const TInt KV1MapWordsOffset = 9;
const TInt KV1MapOffset = 0x1C;
const TInt KV1RecordHeaderSize = 4;
const TInt KV0VoltageOffset = 0;
const TInt KV0Entry1Offset = 8;
const TInt KV0Entry3Offset = 0xC;
const TInt KV0Entry2Offset = 0x10;

struct TAdcCorrection {
	TUint16 iGain;
	TUint16 iOffset;
};

// Calibration without the EEPROM block, from the firmware; the temperature entry copies entry 3 as in version 0
const TUint16 KDefaultVoltage[4] = { 3200, 4200, 3500, 1000 };
const TAdcCorrection KDefaultCorrection = { 100, 0 };

const TInt KNtcFirstDeciKelvin = 2430;
const TInt KNtcStepDeciKelvin = 10;
const TInt KNtcTemperatureBias = 30;
static const TInt16 KNtcTable[] = {
	3751, 3745, 3739, 3733, 3726, 3718, 3710, 3702, 3693, 3684, 3674, 3663, 3652, 3640, 3628, 3614, 3600, 3586,
	3570, 3554, 3537, 3519, 3501, 3481, 3461, 3440, 3417, 3394, 3370, 3345, 3319, 3292, 3264, 3235, 3205, 3174,
	3142, 3110, 3076, 3041, 3006, 2932, 2894, 2856, 2816, 2776, 2735, 2694, 2652, 2610, 2567, 2524, 2480, 2436,
	2392, 2348, 2304, 2260, 2215, 2171, 2127, 2083, 2039, 1996, 1952, 1910, 1867, 1825, 1784, 1743, 1702, 1663,
	1624, 1585, 1547, 1510, 1474, 1438, 1403, 1369, 1335, 1302, 1270, 1239, 1209, 1179, 1150, 1122, 1095, 1068,
	1042, 1017, 992, 969, 945, 923, 901, 880, 860, 840, 821, 802, 784, 767, 750, 733, 718, 702, 687, 673
};
const TInt KNtcPoints = sizeof(KNtcTable) / sizeof(KNtcTable[0]);

const TInt KGaugePeriodMs = 5000;
const TInt KVoltageMin = 2900;
const TInt KVoltageMax = 5500;
const TInt KFilterBase = 3000;
const TInt KFilterMax = 4500;
const TInt KFilterSlots = 10;
const TInt KFilterFromCapacity = 10;
const TInt KCapacityFull = 100;
const TInt KLowBatteryCapacity = 6;

// The reference voltages the firmware learnt while transmitting, per band, and the band it used last
const TInt KVrefBlock = 5093;
const TInt KVrefBlockSize = 0x4C;
const TInt KVrefBandsOffset = 0x38;
const TInt KVrefLastBandOffset = 0x4A;
const TInt KVrefBandEntrySize = 4;
const TInt KVrefBands = 5;

struct TBatteryCalibration {
	TBool iLinearVoltage;
	TUint16 iVoltage[4];
	TAdcCorrection iEntries[KCalibrationEntries];
};

static TBatteryCalibration Calibration;

struct TVoltageFilterState {
	TInt16 iSlots[KFilterSlots];
	TInt iIndex;
	TInt iAverage;
};

struct TGauge {
	const TGaugeProfile* iProfile;
	const TBatteryDef* iBattery;
	TInt iIdleVref;
	TInt iVoltage;
	TInt iCapacity;
	TVoltageFilterState iFilters[EVoltageFilterCount];
	NTimer iTimer;
	TDfc* iDfc;
	TDfc* iObserver;
	NFastMutex iStateLock;
	TBatteryInfo iState;
};

static TGauge Gauge;

static TUint16 ReadU16(const TDesC8& aData, TInt aOffset) {
	return aData[aOffset] | (aData[aOffset + 1] << 8);
}

static TAdcCorrection ReadCorrection(const TDesC8& aData, TInt aOffset) {
	TAdcCorrection correction = { ReadU16(aData, aOffset), ReadU16(aData, aOffset + 2) };
	return correction;
}

static TBool ParseV0(const TDesC8& aData) {
	if (aData.Length() < KV0Entry2Offset + (TInt) sizeof(TAdcCorrection))
		return EFalse;
	for (TInt i = 0; i < 4; ++i)
		Calibration.iVoltage[i] = ReadU16(aData, KV0VoltageOffset + 2 * i);
	Calibration.iEntries[1] = ReadCorrection(aData, KV0Entry1Offset);
	Calibration.iEntries[3] = ReadCorrection(aData, KV0Entry3Offset);
	Calibration.iEntries[2] = ReadCorrection(aData, KV0Entry2Offset);
	Calibration.iEntries[EEntryBatteryTemperature] = Calibration.iEntries[3];
	return ETrue;
}

// A header word, counts, a map and then records of an id, a length and the correction
static TBool ParseV1(const TDesC8& aData) {
	if (aData.Length() < KV1MapOffset)
		return EFalse;
	TInt records = aData[KV1RecordCountOffset];
	TInt offset = KV1MapOffset + aData[KV1MapWordsOffset] * 4;
	for (TInt i = 0; i < records; ++i) {
		if (offset + KV1RecordHeaderSize > aData.Length())
			return EFalse;
		TInt id = aData[offset];
		TInt length = ReadU16(aData, offset + 2);
		if (id >= KCalibrationEntries || length < (TInt) sizeof(TAdcCorrection))
			return EFalse;
		if (offset + KV1RecordHeaderSize + length > aData.Length())
			return EFalse;
		Calibration.iEntries[id] = ReadCorrection(aData, offset + KV1RecordHeaderSize);
		offset += KV1RecordHeaderSize + length;
	}
	TUint32 header = ReadU16(aData, 0) | (ReadU16(aData, 2) << 16);
	Calibration.iLinearVoltage = header != 0;
	return ETrue;
}

static void LoadCalibration() {
	TBuf8<KCalibrationBlockMaxSize> block;
	TInt version = 0;
	TInt r = SiemensEeprom::ReadBlock(KCalibrationBlock, block, version);
	if (r == KErrNone && version == 0 && ParseV0(block))
		return;
	if (r == KErrNone && version == 1 && ParseV1(block))
		return;

	Kern::Printf("Battery: no ADC calibration (%d, version %d), defaults", r, version);
	memclr(&Calibration, sizeof(Calibration));
	memcpy(Calibration.iVoltage, KDefaultVoltage, sizeof(KDefaultVoltage));
	for (TInt i = 1; i <= EEntryBatteryTemperature; ++i)
		Calibration.iEntries[i] = KDefaultCorrection;
}

static TInt Correct(TInt aSample, const TAdcCorrection& aCorrection) {
	return aSample * aCorrection.iGain / 1000 - aCorrection.iOffset;
}

struct TSamples {
	TInt iMean;
	TInt iMax;
};

static TInt MeasureSamples(TUint32 aControl, TInt aSettleNs, TSamples& aSamples) {
	TInt sum = 0;
	aSamples.iMax = 0;
	for (TInt i = 0; i < KSamples; ++i) {
		TInt sample = Pmb8876Assp::MeasureAdc(aControl, i == 0 ? aSettleNs : 0);
		if (sample < 0)
			return sample;
		sum += sample;
		aSamples.iMax = Max(aSamples.iMax, sample);
	}
	aSamples.iMean = sum / KSamples;
	return KErrNone;
}

// The preamplifier offset, from the temperature input measured both ways round; aTemperature gets its normal mean
static TInt MeasureOffset(TInt& aOffset, TSamples& aTemperature) {
	TSamples inverted;
	TInt r = MeasureSamples(KAdcBatteryTemperature, 0, aTemperature);
	if (r == KErrNone)
		r = MeasureSamples(KAdcBatteryTemperature | KAdcInverted, 0, inverted);
	if (r != KErrNone)
		return r;
	TInt offset = (aTemperature.iMean + inverted.iMean) / 2 - KAdcMidpoint;
	aOffset = Max(-KAdcOffsetLimit, Min(KAdcOffsetLimit, offset));
	return KErrNone;
}

static TInt NtcToDeciKelvin(TInt aValue) {
	if (aValue >= KNtcTable[0])
		return KNtcFirstDeciKelvin;
	if (aValue < KNtcTable[KNtcPoints - 1])
		return KNtcFirstDeciKelvin + (KNtcPoints - 1) * KNtcStepDeciKelvin;
	TInt i = 0;
	while (aValue < KNtcTable[i + 1])
		++i;
	TInt fraction = (KNtcTable[i] - aValue) * KNtcStepDeciKelvin / (KNtcTable[i] - KNtcTable[i + 1]);
	return KNtcFirstDeciKelvin + i * KNtcStepDeciKelvin + fraction;
}

static TInt SampleToMilliVolts(TInt aSample) {
	if (Calibration.iLinearVoltage)
		return Correct(aSample, Calibration.iEntries[EEntryBatteryVoltage]) & 0xFFFF;
	const TUint16* v = Calibration.iVoltage;
	return v[1] + (v[2] - aSample) * v[3] / (v[0] - v[2]);
}

// Battery voltage (the highest sample, as the firmware takes the highest outside transmit bursts) and temperature
static TInt MeasureBattery(TInt& aMilliVolts, TInt& aDeciKelvin) {
	TSamples temperature;
	TSamples voltage;
	TInt offset;
	TInt r = MeasureOffset(offset, temperature);
	if (r == KErrNone)
		r = MeasureSamples(KAdcBatteryVoltage, 0, voltage);
	if (r != KErrNone)
		return r;
	aMilliVolts = SampleToMilliVolts(voltage.iMax - offset);
	TInt16 ntc = (TInt16) Correct(temperature.iMean - offset, Calibration.iEntries[EEntryBatteryTemperature]);
	aDeciKelvin = NtcToDeciKelvin(ntc) - KNtcTemperatureBias;
	return KErrNone;
}

// The BSI resistor in ohm at 120 uA after a precharge at 210 uA, or at 60 uA for the large resistors; without a
// sample, the firmware's no-value code, which selects the unknown battery
static TInt MeasureBsi(TBool aLowCurrent, TInt aOffset) {
	TSamples bsi;
	TInt r;
	if (aLowCurrent) {
		r = MeasureSamples(KAdcBsiLowCurrent, KBsiSettleNs, bsi);
	} else {
		Pmb8876Assp::MeasureAdc(KAdcBsiPrecharge, KBsiSettleNs);
		r = MeasureSamples(KAdcBsi, KBsiSettleNs, bsi);
	}
	if (r != KErrNone)
		return KBsiNoValue;
	const TAdcCorrection& correction = Calibration.iEntries[EEntryBsi];
	TInt resistor = correction.iOffset - (bsi.iMean - aOffset) * correction.iGain / 1000;
	return aLowCurrent ? 2 * (resistor & 0x7FFF) : resistor;
}

// The firmware walk: the next battery while the resistor reaches the midpoint to it
static const TBatteryDef* DetectBattery(TInt aOffset) {
	TInt resistor = MeasureBsi(EFalse, aOffset);
	TInt i = 0;
	for (; i < KBatteryDefCount - 1; ++i) {
		if (i == KBsiLowCurrentFromIndex)
			resistor = MeasureBsi(ETrue, aOffset);
		if (resistor < (KBatteryDefs[i].iResistor + KBatteryDefs[i + 1].iResistor) / 2)
			break;
	}
	Kern::Printf("Battery: BSI %d ohm, id %d", resistor, KBatteryDefs[i].iId);
	return &KBatteryDefs[i];
}

static const TGaugeProfile* SelectProfile(TInt aHwid) {
	for (TInt i = 0; i < KHwidGaugeProfileCount; ++i) {
		if (KHwidGaugeProfiles[i].iHwid == aHwid)
			return &KGaugeProfiles[KHwidGaugeProfiles[i].iProfile];
	}
	return &KGaugeProfiles[KDefaultGaugeProfile];
}

// The idle reference voltage the firmware learnt for its last band, or the profile's default
static TInt LoadIdleVref(const TGaugeProfile& aProfile) {
	TBuf8<KVrefBlockSize> block;
	TInt version;
	if (SiemensEeprom::ReadBlock(KVrefBlock, block, version) != KErrNone || block.Length() < KVrefBlockSize)
		return aProfile.iIdleVrefDefault;
	TInt band = ReadU16(block, KVrefLastBandOffset);
	if (band >= KVrefBands)
		return aProfile.iIdleVrefDefault;
	TInt idle = ReadU16(block, KVrefBandsOffset + band * KVrefBandEntrySize);
	TInt tx = ReadU16(block, KVrefBandsOffset + band * KVrefBandEntrySize + 2);
	if (tx < aProfile.iTxVrefMin || tx > aProfile.iTxVrefMax)
		return aProfile.iIdleVrefDefault;
	if (idle < aProfile.iIdleVrefMin || idle > aProfile.iIdleVrefMax)
		return aProfile.iIdleVrefDefault;
	return idle;
}

static TInt ShiftSigned(TInt aValue, TInt aShift) {
	TInt magnitude = Abs(aValue);
	magnitude = aShift > 0 ? magnitude << aShift : magnitude >> -aShift;
	return aValue < 0 ? -magnitude : magnitude;
}

static TInt EvaluatePwl(const TPwlTable& aTable, TInt aX) {
	TInt i = 0;
	TInt y;
	for (;;) {
		const TPwlSegment& segment = aTable.iSegments[i];
		if (aX >= segment.iX0 && aX < segment.iX1) {
			y = segment.iY0 + ShiftSigned(segment.iSlope * (aX - segment.iX0), segment.iShift);
			break;
		}
		TInt next = aX < segment.iX0 ? i - 1 : i + 1;
		if (next < 0 || next >= aTable.iCount) {
			y = segment.iY0;
			break;
		}
		i = next;
	}
	return ShiftSigned(y, aTable.iOutputShift);
}

static TInt VoltageToCapacity(TInt aMilliVolts) {
	TInt reference = Max(EvaluatePwl(Gauge.iBattery->iCapacity, Gauge.iIdleVref), 1);
	TInt depth = EvaluatePwl(Gauge.iBattery->iCapacity, aMilliVolts);
	return KCapacityFull - Min(KCapacityFull, KCapacityFull * depth / reference);
}

static void FilterInit(TInt aMilliVolts) {
	TInt base = aMilliVolts >= KFilterBase ? aMilliVolts - KFilterBase : 0;
	for (TInt f = 0; f < EVoltageFilterCount; ++f) {
		TVoltageFilterState& filter = Gauge.iFilters[f];
		filter.iAverage = base + KVoltageFilters[f].iInitOffset;
		for (TInt i = 0; i < KFilterSlots; ++i)
			filter.iSlots[i] = filter.iAverage;
		filter.iIndex = 0;
	}
}

static void FilterFill(TVoltageFilterState& aFilter, TInt aValue) {
	for (TInt i = 0; i < KFilterSlots; ++i)
		aFilter.iSlots[i] = aValue;
	aFilter.iAverage = aValue;
}

// One voltage into the firmware filter: steps are limited and compressed above a knee, and a filter far from its
// partner restarts from the sample
static void FilterPush(TVoltageFilter aIndex, TInt aMilliVolts, TBool aCharging) {
	if (aMilliVolts < KFilterBase || aMilliVolts > KFilterMax)
		return;
	TVoltageFilterState& filter = Gauge.iFilters[aIndex];
	const TVoltageFilterParams& p = KVoltageFilters[aIndex];
	TInt sample = aMilliVolts - KFilterBase;
	TInt step = (TInt16) (sample - filter.iAverage);
	if (step == 0)
		return;

	if (step < 0) {
		if (filter.iAverage + p.iMarginDown > Gauge.iFilters[p.iPartnerDown].iAverage && p.iChargingDown == aCharging) {
			FilterFill(filter, sample);
			step = Min(0, sample - filter.iAverage);
		}
		step = Max(step, -p.iMaxDown);
		if (step <= -p.iKneeDown)
			step = (step + p.iKneeDown) * p.iPercentDown / 100 - p.iKneeDown;
	} else {
		if (filter.iAverage + p.iMarginUp < Gauge.iFilters[p.iPartnerUp].iAverage && p.iChargingUp == aCharging) {
			FilterFill(filter, sample);
			step = Max(0, sample - filter.iAverage);
		}
		step = Min(step, p.iMaxUp);
		if (step >= p.iKneeUp)
			step = (step - p.iKneeUp) * p.iPercentUp / 100 + p.iKneeUp;
	}

	filter.iSlots[filter.iIndex] = filter.iAverage + step;
	filter.iIndex = (filter.iIndex + 1) % KFilterSlots;
	TInt sum = 0;
	for (TInt i = 0; i < KFilterSlots; ++i)
		sum += filter.iSlots[i];
	filter.iAverage = sum / KFilterSlots;
}

static TInt ReadVoltage(TInt& aDeciKelvin) {
	TInt milliVolts;
	TInt r = MeasureBattery(milliVolts, aDeciKelvin);
	if (r != KErrNone)
		return r;
	if (milliVolts < KVoltageMin || milliVolts > KVoltageMax)
		return KErrCorrupt;
	Gauge.iVoltage = milliVolts;
	return KErrNone;
}

// Publish a new state; returns whether an observer must hear of it
static TBool PublishState(TInt aMilliVolts, TInt aDeciKelvin) {
	TBatteryInfo state;
	state.iMilliVolts = aMilliVolts;
	state.iDeciKelvin = aDeciKelvin;
	state.iCapacity = EvaluatePwl(KCapacityRemap, Gauge.iCapacity);
	state.iLow = state.iCapacity < KLowBatteryCapacity;

	NKern::FMWait(&Gauge.iStateLock);
	TBool changed = state.iCapacity != Gauge.iState.iCapacity || state.iLow != Gauge.iState.iLow;
	Gauge.iState = state;
	NKern::FMSignal(&Gauge.iStateLock);
	return changed;
}

static void GaugeUpdate(TAny*) {
	TInt deciKelvin = Gauge.iState.iDeciKelvin;
	ReadVoltage(deciKelvin);
	TInt milliVolts = Gauge.iVoltage;
	FilterPush(EVoltageFilterIdle, milliVolts, EFalse);
	TInt gaugeVoltage = Gauge.iCapacity >= KFilterFromCapacity ?
		Gauge.iFilters[EVoltageFilterIdle].iAverage + KFilterBase : milliVolts;
	Gauge.iCapacity = Min(Gauge.iCapacity, VoltageToCapacity(gaugeVoltage));

	TBool changed = PublishState(milliVolts, deciKelvin);
	if (changed && Gauge.iObserver != NULL)
		Gauge.iObserver->Enque();
	Gauge.iTimer.OneShot(NKern::TimerTicks(KGaugePeriodMs), *Gauge.iDfc);
}

TInt SiemensBatteryInit(TInt aHwid) {
	LoadCalibration();
	Gauge.iProfile = SelectProfile(aHwid);
	Gauge.iIdleVref = LoadIdleVref(*Gauge.iProfile);

	TSamples temperature;
	TInt offset = 0;
	TInt r = MeasureOffset(offset, temperature);
	if (r != KErrNone)
		Kern::Printf("Battery: no ADC sample (%d)", r);
	Gauge.iBattery = DetectBattery(r == KErrNone ? offset : 0);

	TInt deciKelvin = 0;
	r = ReadVoltage(deciKelvin);
	if (r != KErrNone)
		return r;
	TInt voltage = Gauge.iVoltage;
	TInt milliVolts = voltage + Gauge.iProfile->iVoltageBootAdd;
	Gauge.iCapacity = VoltageToCapacity(milliVolts);
	FilterInit(milliVolts);
	PublishState(milliVolts, deciKelvin);
	Kern::Printf("Battery: %d mV, %d.%d C, idle Vref %d mV, capacity %d %%", milliVolts, (deciKelvin - 2730) / 10,
		Abs(deciKelvin - 2730) % 10, Gauge.iIdleVref, Gauge.iState.iCapacity);

	Gauge.iDfc = new TDfc(GaugeUpdate, NULL, Kern::DfcQue0(), 1);
	if (Gauge.iDfc == NULL)
		Kern::Fault("BatteryInit", KErrNoMemory);
	Gauge.iTimer.OneShot(NKern::TimerTicks(KGaugePeriodMs), *Gauge.iDfc);
	return voltage;
}

EXPORT_C void Battery::GetState(TBatteryInfo& aState) {
	NKern::FMWait(&Gauge.iStateLock);
	aState = Gauge.iState;
	NKern::FMSignal(&Gauge.iStateLock);
}

EXPORT_C void Battery::NotifyChange(TDfc* aDfc) {
	Gauge.iObserver = aDfc;
}
