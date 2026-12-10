#include <kernel/kernel.h>
#include <pmb8876_assp.h>
#include <battery.h>
#include <siemens_eeprom.h>
#include <siemens_board.h>

// Battery voltage and temperature as the phone firmware measures them (its AMC driver): the ADC words of its channel
// table, and a linear correction per channel from EELITE block 67. The temperature input is measured both ways round:
// the mean of the two samples gives the preamplifier offset, which corrects every sample. NTC table and formulas of
// the firmware.
const TUint32 KAdcBatteryVoltage = 0x0002;
const TUint32 KAdcBatteryTemperature = 0x4018;
const TUint32 KAdcInverted = 0x0040;
const TInt KAdcMidpoint = 0x800;
const TInt KAdcOffsetLimit = 30;
const TInt KSamples = 8;

const TInt KCalibrationBlock = 67;
const TInt KCalibrationBlockMaxSize = 512;
const TInt KCalibrationEntries = 12;
const TInt KV1HeaderWordSize = 4;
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

enum TCalibrationEntry {
	EEntryBatteryVoltage = 0,
	EEntryBatteryTemperature = 4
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

struct TBatteryCalibration {
	TBool iLinearVoltage;
	TUint16 iVoltage[4];
	TAdcCorrection iEntries[KCalibrationEntries];
};

static TBatteryCalibration Calibration;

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

void SiemensBatteryInit() {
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

static TInt MeasureMean(TUint32 aControl, TInt& aMean) {
	TInt sum = 0;
	for (TInt i = 0; i < KSamples; ++i) {
		TInt sample = Pmb8876Assp::MeasureAdc(aControl);
		if (sample < 0)
			return sample;
		sum += sample;
	}
	aMean = sum / KSamples;
	return KErrNone;
}

static TInt Correct(TInt aSample, const TAdcCorrection& aCorrection) {
	return aSample * aCorrection.iGain / 1000 - aCorrection.iOffset;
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

EXPORT_C TInt Battery::Measure(TBatteryMeasurement& aMeasurement) {
	TInt temperature;
	TInt temperatureInverted;
	TInt voltage;
	TInt r = MeasureMean(KAdcBatteryTemperature, temperature);
	if (r == KErrNone)
		r = MeasureMean(KAdcBatteryTemperature | KAdcInverted, temperatureInverted);
	if (r == KErrNone)
		r = MeasureMean(KAdcBatteryVoltage, voltage);
	if (r != KErrNone)
		return r;

	TInt offset = (temperature + temperatureInverted) / 2 - KAdcMidpoint;
	offset = Max(-KAdcOffsetLimit, Min(KAdcOffsetLimit, offset));
	voltage -= offset;
	temperature -= offset;

	if (Calibration.iLinearVoltage) {
		aMeasurement.iMilliVolts = Correct(voltage, Calibration.iEntries[EEntryBatteryVoltage]) & 0xFFFF;
	} else {
		const TUint16* v = Calibration.iVoltage;
		aMeasurement.iMilliVolts = v[1] + (v[2] - voltage) * v[3] / (v[0] - v[2]);
	}
	TInt16 ntc = (TInt16) Correct(temperature, Calibration.iEntries[EEntryBatteryTemperature]);
	aMeasurement.iDeciKelvin = NtcToDeciKelvin(ntc) - KNtcTemperatureBias;
	return KErrNone;
}
