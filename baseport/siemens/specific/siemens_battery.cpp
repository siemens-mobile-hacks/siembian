#include <kernel/kernel.h>
#include <pmb8876_assp.h>
#include <battery.h>
#include <siemens_eeprom.h>
#include <siemens_board.h>
#include "siemens_battery_tables.h"

// EL71 v45 AMC boot list A01D9140, channel words A01DEEDC and setup A01AFAE8.
const TUint32 KAdcBatteryVoltage = 0x0002;
const TUint32 KAdcBatteryTemperature = 0x4018;
const TUint32 KAdcBsi = 0x4008;
const TUint32 KAdcBsiPrecharge = 0x7008;
const TUint32 KAdcBsiLowCurrent = 0x2008;
const TUint32 KAdcInverted = 0x0040;
const TInt KAdcMidpoint = 0x800;
const TInt KAdcOffsetLimit = 30;
const TInt KAdcNoValue = 0xFFFE;
const TInt KBsiSettleNs = 400000;
const TInt KBsiInverseSettleNs = 50000;
const TInt KBsiLowSettleNs = 250000;
const TInt KBsiLowInverseSettleNs = 100000;
const TInt KBsiLowCurrentFromIndex = 20;

enum TCalibrationEntry {
	EEntryBatteryVoltage = 0,
	EEntryBsi = 2,
	EEntryBatteryTemperature = 4
};

const TInt KCalibrationBlock = 67;
const TInt KCalibrationBlockMaxSize = 512;
const TInt KCalibrationEntries = 12;
const TInt KV1RecordCountOffset = 6;
const TInt KV1MapCountOffset = 7;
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
// PWCS gauge validation (EL71 v45 A01A8838), separate from the startup decision.
const TInt KVoltageMin = 2900;
const TInt KVoltageMax = 5500;
const TInt KGaugeFallbackMv = 4200;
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
	return Calibration.iVoltage[0] != Calibration.iVoltage[2];
}

// A header word, counts, a map and then records of an id, a length and the correction
static TBool ParseV1(const TDesC8& aData) {
	if (aData.Length() < KV1MapOffset)
		return EFalse;
	TInt maps = aData[KV1MapCountOffset];
	TInt words = aData[KV1MapWordsOffset];
	TInt offset = KV1MapOffset + words * 4;
	if (maps > words || offset > aData.Length())
		return EFalse;
	for (TInt i = 0; i < maps; ++i) {
		if (aData[KV1MapOffset + i * 4] >= KCalibrationEntries)
			return EFalse;
	}

	TUint32 header = ReadU16(aData, 0) | ((TUint32) ReadU16(aData, 2) << 16);
	Calibration.iLinearVoltage = header != 0;
	TInt records = aData[KV1RecordCountOffset];
	for (TInt i = 0; i < records; ++i) {
		if (offset + KV1RecordHeaderSize > aData.Length())
			return EFalse;
		TInt id = aData[offset];
		TInt length = ReadU16(aData, offset + 2);
		offset += KV1RecordHeaderSize;
		if (id >= KCalibrationEntries || offset + length > aData.Length())
			return EFalse;
		if (id == EEntryBatteryVoltage && !Calibration.iLinearVoltage) {
			if (length < (TInt) sizeof(Calibration.iVoltage))
				return EFalse;
			for (TInt n = 0; n < 4; ++n)
				Calibration.iVoltage[n] = ReadU16(aData, offset + n * 2);
		} else if (length >= (TInt) sizeof(TAdcCorrection)) {
			Calibration.iEntries[id] = ReadCorrection(aData, offset);
		}
		offset += length;
	}
	return Calibration.iLinearVoltage ? Calibration.iEntries[EEntryBatteryVoltage].iGain != 0 :
		Calibration.iVoltage[0] != Calibration.iVoltage[2];
}

static TInt LoadCalibration() {
	TBuf8<KCalibrationBlockMaxSize> block;
	TInt version = 0;
	TInt r = SiemensEeprom::ReadBlock(KCalibrationBlock, block, version);
	if (r != KErrNone && r != KErrNotFound) {
		Kern::Printf("ADC: EELITE 67 read failed (%d)", r);
		return r;
	}
	TInt first = 0;
	while (first < block.Length() && block[first] == 0xFF)
		++first;
	if (r == KErrNotFound || first == block.Length()) {
		Kern::Printf("ADC: EELITE 67 absent or erased, firmware defaults");
		memclr(&Calibration, sizeof(Calibration));
		memcpy(Calibration.iVoltage, KDefaultVoltage, sizeof(KDefaultVoltage));
		for (TInt i = 1; i <= EEntryBatteryTemperature; ++i)
			Calibration.iEntries[i] = KDefaultCorrection;
	} else {
		TBool valid = (version == 0 && ParseV0(block)) || (version == 1 && ParseV1(block));
		Kern::Printf("ADC: EELITE 67 v%d, %d bytes, %s", version, block.Length(), valid ? "parsed" : "invalid VBAT or layout");
		if (!valid)
			return KErrCorrupt;
		if (!Calibration.iEntries[EEntryBatteryTemperature].iGain) {
			Kern::Printf("ADC: missing or invalid NTC calibration");
			return KErrCorrupt;
		}
	}
	if (!Calibration.iLinearVoltage) {
		const TUint16* v = Calibration.iVoltage;
		Kern::Printf("ADC: VBAT two-point %d/%d/%d/%d", v[0], v[1], v[2], v[3]);
	}
	for (TInt i = Calibration.iLinearVoltage ? 0 : 1; i <= EEntryBatteryTemperature; ++i) {
		const TAdcCorrection& entry = Calibration.iEntries[i];
		Kern::Printf("ADC: ch%d gain %d offset 0x%04x", i, entry.iGain, entry.iOffset);
	}
	return KErrNone;
}

static TInt Correct(TInt aSample, const TAdcCorrection& aCorrection) {
	return aSample * aCorrection.iGain / 1000 - aCorrection.iOffset;
}

static TInt NtcToDeciKelvin(TInt aValue) {
	if (aValue >= KNtcTable[0])
		return KNtcFirstDeciKelvin;
	if (aValue < KNtcTable[KNtcPoints - 1])
		return KNtcFirstDeciKelvin + KNtcPoints * KNtcStepDeciKelvin;
	TInt i = 0;
	while (aValue < KNtcTable[i + 1])
		++i;
	TInt fraction = (KNtcTable[i] - aValue) * KNtcStepDeciKelvin / (KNtcTable[i] - KNtcTable[i + 1]);
	return KNtcFirstDeciKelvin + i * KNtcStepDeciKelvin + fraction;
}

static TInt SampleToMilliVolts(TInt aSample) {
	if (Calibration.iLinearVoltage)
		return Correct(aSample, Calibration.iEntries[EEntryBatteryVoltage]);
	const TUint16* v = Calibration.iVoltage;
	return v[1] + (TInt) (((TInt64) (v[2] - aSample) * v[3]) / (v[0] - v[2]));
}

static const TBatteryDef* DetectBattery(TInt aBsi, TInt aLowCurrentBsi) {
	TInt resistor = aBsi;
	TInt i = 0;
	for (; i < KBatteryDefCount - 1; ++i) {
		if (i == KBsiLowCurrentFromIndex)
			resistor = aLowCurrentBsi;
		if (resistor < (KBatteryDefs[i].iResistor + KBatteryDefs[i + 1].iResistor) / 2)
			break;
	}
	const TBatteryDef& battery = KBatteryDefs[i];
	if (aBsi == KAdcNoValue) {
		Kern::Printf("Battery: BSI unavailable, missing or invalid calibration");
	} else {
		Kern::Printf("Battery: BSI %d ohm (nominal %d)", resistor, battery.iResistor);
	}
	Kern::Printf("Battery: id %d, vendor %s, model %s", battery.iId, battery.iVendor, battery.iName);
	Kern::Printf("Battery: model %d mAh, BSI definition %d mAh", battery.iModelCapacityMah, battery.iDefinitionCapacityMah);
	return &battery;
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

static TInt MeasureVoltage(TInt& aDeciKelvin, TBool aStartup) {
	TInt raw[6];
	TInt inverse[6];
	const TAdcStep sequence[] = {
		{ KAdcBatteryVoltage, 0, &raw[0] },
		{ KAdcBatteryVoltage | KAdcInverted, 0, &inverse[0] },
		{ KAdcBatteryTemperature, 0, &raw[4] },
		{ KAdcBatteryTemperature | KAdcInverted, 0, &inverse[4] },
		{ KAdcBatteryTemperature, 0, &raw[1] },
		{ KAdcBatteryTemperature | KAdcInverted, 0, &inverse[1] },
		{ KAdcBatteryTemperature, 0, &raw[3] },
		{ KAdcBatteryTemperature | KAdcInverted, 0, &inverse[3] },
		{ KAdcBsiPrecharge, KBsiSettleNs, NULL },
		{ KAdcBsi, KBsiSettleNs, &raw[2] },
		{ KAdcBsi | KAdcInverted, KBsiInverseSettleNs, &inverse[2] },
		{ KAdcBsiLowCurrent, KBsiLowSettleNs, &raw[5] },
		{ KAdcBsiLowCurrent | KAdcInverted, KBsiLowInverseSettleNs, &inverse[5] }
	};
	TInt r = Pmb8876Assp::MeasureAdcSequence(sequence, aStartup ? sizeof(sequence) / sizeof(sequence[0]) : 4);
	if (r != KErrNone)
		return r;

	TInt offset = (raw[4] + inverse[4]) / 2 - KAdcMidpoint;
	offset = Max(-KAdcOffsetLimit, Min(KAdcOffsetLimit, offset));
	TInt milliVolts = SampleToMilliVolts(raw[0] - offset);
	TInt16 ntc = (TInt16) Correct(raw[4] - offset, Calibration.iEntries[EEntryBatteryTemperature]);
	if (aStartup) {
		Kern::Printf("Battery: VBAT %d mV, ADC %d/%d, offset %d, corrected %d",
			milliVolts, raw[0], inverse[0], offset, raw[0] - offset);
		Kern::Printf("ADC: NTC %d/%d calibrated %d, ch1 %d, ch3 %d", raw[4], inverse[4], ntc,
			(TInt16) Correct(raw[1] - offset, Calibration.iEntries[1]),
			(TInt16) Correct(raw[3] - offset, Calibration.iEntries[3]));
		const TAdcCorrection& bsi = Calibration.iEntries[EEntryBsi];
		if (bsi.iGain) {
			TInt high = -Correct(raw[2] - offset, bsi) & 0xFFFF;
			TInt low = 2 * (-Correct(raw[5] - offset, bsi) & 0x7FFF);
			Kern::Printf("ADC: BSI 120 uA %d/%d = %d ohm, 60 uA %d/%d = %d ohm",
				raw[2], inverse[2], high, raw[5], inverse[5], low);
			Gauge.iBattery = DetectBattery(high, low);
		} else {
			Gauge.iBattery = DetectBattery(KAdcNoValue, KAdcNoValue);
		}
	}
	if (milliVolts < 0 || milliVolts >= KAdcNoValue) {
		if (aStartup)
			Kern::Printf("Battery: invalid calibrated VBAT %d mV", milliVolts);
		return KErrCorrupt;
	}
	aDeciKelvin = NtcToDeciKelvin(ntc) - KNtcTemperatureBias;
	return milliVolts;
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
	TInt measured = MeasureVoltage(deciKelvin, EFalse);
	if (measured >= KVoltageMin && measured <= KVoltageMax)
		Gauge.iVoltage = measured;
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
	TInt r = LoadCalibration();
	if (r != KErrNone)
		return r;
	Gauge.iProfile = SelectProfile(aHwid);
	Gauge.iIdleVref = LoadIdleVref(*Gauge.iProfile);

	TInt deciKelvin = 0;
	TInt voltage = MeasureVoltage(deciKelvin, ETrue);
	if (voltage < 0)
		return voltage;

	Gauge.iVoltage = voltage;
	if (voltage < KVoltageMin || voltage > KVoltageMax) {
		Gauge.iVoltage = KGaugeFallbackMv;
		Kern::Printf("Battery: VBAT outside PWCS %d..%d mV, gauge fallback %d mV", KVoltageMin, KVoltageMax, KGaugeFallbackMv);
	}
	TInt milliVolts = Gauge.iVoltage + Gauge.iProfile->iVoltageBootAdd;
	Gauge.iCapacity = VoltageToCapacity(milliVolts);
	FilterInit(milliVolts);
	PublishState(milliVolts, deciKelvin);
	TInt deciCelsius = deciKelvin - 2730;
	Kern::Printf("Battery: gauge %d mV, %s%d.%d C, idle Vref %d mV, capacity %d %%",
		milliVolts, deciCelsius < 0 ? "-" : "", Abs(deciCelsius) / 10, Abs(deciCelsius) % 10,
		Gauge.iIdleVref, Gauge.iState.iCapacity);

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
