#include <kernel/kernel.h>
#include <drivers/iic.h>
#include <drivers/iic_channel.h>
#include <pasic.h>
#include <pmic.h>
#include <siemens_board.h>
#include <D1094XX.h>

const TInt KPasicI2cChannel = 0;
const TInt KPasicI2cTimeoutMs = 100;
const TInt KPasicI2cGranularity = 8;
const TUint8 KPasicMutexOrder = KMutexOrdGeneral0;
_LIT(KPasicMutexName, "Pasic");

const TUint KPasicShadowCount = D1094XX_AUDIO_CONTROL_2 + 1;
const TInt KPasicLedPatternCount = D1094XX_LED_PATTERN_5 - D1094XX_LED_PATTERN_1 + 1;

// SUPPLY_VOLTAGE_2 and CHARGE_CONTROL are changed only bit by bit on the chip, and the firmware never touches these
// bits of them
const TUint8 KSupplyVoltageFixedBits = D1094XX_SUPPLY_VOLTAGE_2_VBUCK;
const TUint8 KChargeControlFixedBits = 0x24;

const TInt KLightRawMax = 80;
const TInt KVibraRawMax = 84;
const TInt KVibraFullDrive = 0x118;
const TUint8 KVibraFullDriveRaw = 0x80;
const TUint8 KLightMasterLegacyMask = D1094XX_LIGHT_CONTROL_MASTER_EN;
const TUint8 KLightMasterMask = D1094XX_LIGHT_CONTROL_MASTER_EN | D1094XX_LIGHT_CONTROL_PWM2_EN |
	D1094XX_LIGHT_CONTROL_PWM1_EN;
const TInt KSliModeKeep = 4;
const TInt KSliModeSettleMs = 18;
const TInt KLightBoostSettleMs = 9;
const TInt KVboostOnCode = 0x0B;
const TInt KOutportModeMax = D1094XX_OUTPORT_CONTROL_MODE >> D1094XX_OUTPORT_CONTROL_MODE_SHIFT;

enum TPasicFamily {
	EPasicFamilyMozart4,
	EPasicFamilyTwigo4,
	EPasicFamilyMozart5,
	EPasicFamilyTwigo5,
	EPasicFamilyMozart6,
	EPasicFamilyTwigo6,
	EPasicFamilyUnknown
};

struct TPasicRegisterValue {
	TUint8 iRegister;
	TUint8 iValue;
};

static const TPasicRegisterValue KPasicResetShadows[] = {
	{D1094XX_IRQ_MASK_1, 0x0A},
	{D1094XX_IRQ_MASK_2, 0x40},
	{D1094XX_SUPPLY_ENABLE_2, 0x09},
	{D1094XX_POWER, 0x10},
	{D1094XX_AMPLIFIER_GAIN_0, 0x39},
	{D1094XX_AMPLIFIER_GAIN_1, 0x39},
	{D1094XX_AMPLIFIER_GAIN_2, 0x79},
	{D1094XX_AMPLIFIER_GAIN_3, 0x39},
	{D1094XX_AMPLIFIER_GAIN_4_5, 0x39},
	{D1094XX_AMPLIFIER_GAIN_6, 0x39},
	{D1094XX_AMPLIFIER_GAIN_7_8, 0x39},
	{D1094XX_AMPLIFIER_GAIN_9, 0x39},
	{D1094XX_OUTPORT_CONTROL, 0x02},
	{D1094XX_STEREO_MODE, 0x03},
};

static const TUint8 KPasicAudioWrites[] = {
	D1094XX_AMPLIFIER_GAIN_0, D1094XX_AMPLIFIER_GAIN_1, D1094XX_AMPLIFIER_GAIN_2, D1094XX_AMPLIFIER_GAIN_3,
	D1094XX_AMPLIFIER_GAIN_4_5, D1094XX_AMPLIFIER_GAIN_6, D1094XX_AMPLIFIER_GAIN_7_8, D1094XX_AMPLIFIER_GAIN_9,
	D1094XX_STEREO_MODE
};

static const TPasicRegisterValue KPasicModel4Shadows[] = {
	{D1094XX_SUPPLY_ENABLE_1, 0x0D},
	{D1094XX_SUPPLY_ENABLE_2, 0x01},
	{D1094XX_SUPPLY_ENABLE_3, 0x00},
	{D1094XX_SUPPLY_VOLTAGE_1, 0xB7},
	{D1094XX_SUPPLY_VOLTAGE_2, 0x0E},
	{D1094XX_SUPPLY_VOLTAGE_3, 0x01},
	{D1094XX_LIGHT_ENABLE, 0x06},
	{D1094XX_CHARGE_CONTROL, 0x00},
	{D1094XX_LIGHT_CONTROL, 0x01},
};

static const TUint8 KPasicModel4Writes[] = {
	D1094XX_SUPPLY_ENABLE_2, D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_ENABLE_3, D1094XX_SUPPLY_VOLTAGE_1,
	D1094XX_LIGHT_CONTROL
};

static const TPasicRegisterValue KPasicModel5Shadows[] = {
	{D1094XX_SUPPLY_ENABLE_1, 0x0D},
	{D1094XX_SUPPLY_ENABLE_2, 0x09},
	{D1094XX_SUPPLY_ENABLE_3, 0x00},
	{D1094XX_SUPPLY_VOLTAGE_1, 0xFF},
	{D1094XX_SUPPLY_VOLTAGE_2, 0x06},
	{D1094XX_SUPPLY_VOLTAGE_3, 0x12},
	{D1094XX_LIGHT_ENABLE, 0x07},
	{D1094XX_CHARGE_CONTROL, 0x00},
	{D1094XX_LIGHT_CONTROL, 0x3A},
};

static const TUint8 KPasicModel5Writes[] = {
	D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_VOLTAGE_3, D1094XX_LIGHT_ENABLE, D1094XX_LIGHT_CONTROL
};

const TUint8 KPasicModel6LightControl = 0xBA;

static const TUint8 KSliModeLightControl[] = {0x00, 0x01, 0x03, 0x03};
static const TUint8 KSliModePatterns[][KPasicLedPatternCount] = {
	{0x00, 0x00, 0x00, 0x00, 0x00},
	{0x00, 0x00, 0x00, 0x00, 0x00},
	{0x01, 0x00, 0x00, 0x00, 0x00},
	{0x00, 0x01, 0x00, 0x01, 0x00},
};

static DMutex* PasicLock;
static TUint8 PasicShadow[KPasicShadowCount];
static TPasicFamily PasicFamily = EPasicFamilyUnknown;
static TInt PasicRevision;
static TInt PasicSliMode = KErrNotReady;
static TBool LightBoostOn;
static const TSiemensModel* PasicModel;

class TPasicLock {
public:
	TPasicLock() {
		NKern::ThreadEnterCS();
		Kern::MutexWait(*PasicLock);
	}
	~TPasicLock() {
		Kern::MutexSignal(*PasicLock);
		NKern::ThreadLeaveCS();
	}
};

static TInt BusId() {
	TInt busId = 0;
	SET_BUS_TYPE(busId, DIicBusChannel::EI2c);
	SET_CHAN_NUM(busId, KPasicI2cChannel);
	SET_SLAVE_ADDR(busId, D1094XX_I2C_ADDR);
	return busId;
}

static TInt Transfer(TIicBusTransfer& aFirstTransfer) {
	TConfigI2cBufV01 header;
	header().iAddrType = EI2cAddr7Bit;
	header().iClkSpeedHz = 0;
	header().iEndianness = ELittleEndian;
	header().iTimeoutPeriod = KPasicI2cTimeoutMs;
	TIicBusTransaction transaction(&header, &aFirstTransfer);
	return IicBus::QueueTransaction(BusId(), &transaction);
}

static TInt ReadChip(TUint aRegister, TUint8& aValue) {
	TBuf8<1> address;
	address.Append(aRegister);
	TBuf8<1> value;
	value.SetLength(1);
	TIicBusTransfer readValue(TIicBusTransfer::EMasterRead, KPasicI2cGranularity, &value);
	TIicBusTransfer writeAddress(TIicBusTransfer::EMasterWrite, KPasicI2cGranularity, &address);
	writeAddress.LinkAfter(&readValue);
	TInt r = Transfer(writeAddress);
	if (r == KErrNone)
		aValue = value[0];
	return r;
}

static TInt WriteChip(TUint aRegister, const TUint8* aValues, TInt aCount) {
	TBuf8<1 + KPasicLedPatternCount> data;
	data.Append(aRegister);
	data.Append(aValues, aCount);
	TIicBusTransfer write(TIicBusTransfer::EMasterWrite, KPasicI2cGranularity, &data);
	return Transfer(write);
}

static TUint8 FixedBits(TUint aRegister) {
	switch (aRegister) {
		case D1094XX_SUPPLY_VOLTAGE_2:
			return KSupplyVoltageFixedBits;
		case D1094XX_CHARGE_CONTROL:
			return KChargeControlFixedBits;
		default:
			return 0;
	}
}

static TBool IsChangedBitwise(TUint aRegister) {
	return aRegister == D1094XX_SUPPLY_VOLTAGE_2 || aRegister == D1094XX_CHARGE_CONTROL;
}

static TInt WriteShadow(TUint aRegister) {
	if (IsChangedBitwise(aRegister))
		return KErrAccessDenied;
	return WriteChip(aRegister, &PasicShadow[aRegister], 1);
}

static TInt WriteShadows(const TUint8* aRegisters, TInt aCount) {
	for (TInt i = 0; i < aCount; ++i) {
		TInt r = WriteShadow(aRegisters[i]);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

// Updates the shadow and the chip register with one read-modify-write each for the cleared and the set bits
static TInt ChangeBits(TUint aRegister, TUint8 aClear, TUint8 aSet) {
	if (((aClear | aSet) & FixedBits(aRegister)) != 0)
		return KErrAccessDenied;
	PasicShadow[aRegister] = (PasicShadow[aRegister] & ~aClear) | aSet;
	TUint8 value;
	TInt r = ReadChip(aRegister, value);
	if (r != KErrNone)
		return r;
	value = (value & ~aClear) | aSet;
	return WriteChip(aRegister, &value, 1);
}

static void SetShadowBits(TUint aRegister, TUint8 aMask, TBool aSet) {
	PasicShadow[aRegister] = aSet ? (PasicShadow[aRegister] | aMask) : (PasicShadow[aRegister] & ~aMask);
}

static void SetShadowField(TUint aRegister, TUint8 aMask, TUint8 aValue) {
	PasicShadow[aRegister] = (PasicShadow[aRegister] & ~aMask) | aValue;
}

static TInt SetEnableBits(TUint aRegister, TUint8 aMask, TBool aEnable) {
	SetShadowBits(aRegister, aMask, aEnable);
	return WriteShadow(aRegister);
}

static void SeedShadows(const TPasicRegisterValue* aValues, TInt aCount) {
	for (TInt i = 0; i < aCount; ++i)
		PasicShadow[aValues[i].iRegister] = aValues[i].iValue;
}

static TPasicFamily DecodeFamily(TUint8 aIdentification) {
	switch (aIdentification & (D1094XX_IDENTIFICATION_VENDOR | D1094XX_IDENTIFICATION_MODEL)) {
		case D1094XX_IDENTIFICATION_VENDOR_DIALOG | 4:
			return EPasicFamilyMozart4;
		case D1094XX_IDENTIFICATION_VENDOR_ST | 4:
			return EPasicFamilyTwigo4;
		case D1094XX_IDENTIFICATION_VENDOR_DIALOG | 5:
			return EPasicFamilyMozart5;
		case D1094XX_IDENTIFICATION_VENDOR_ST | 5:
			return EPasicFamilyTwigo5;
		case D1094XX_IDENTIFICATION_VENDOR_DIALOG | 6:
			return EPasicFamilyMozart6;
		case D1094XX_IDENTIFICATION_VENDOR_ST | 6:
			return EPasicFamilyTwigo6;
		default:
			return EPasicFamilyUnknown;
	}
}

static TBool IsModel4LegacyRevision(TInt aTwigoLastRevision) {
	if (PasicFamily == EPasicFamilyMozart4)
		return PasicRevision == 9 || PasicRevision == 15;
	return PasicFamily == EPasicFamilyTwigo4 && PasicRevision <= aTwigoLastRevision;
}

static TInt SetUpModel4() {
	SeedShadows(KPasicModel4Shadows, sizeof(KPasicModel4Shadows) / sizeof(KPasicModel4Shadows[0]));
	if (PasicModel->iPasicVregmem2Off)
		SetShadowBits(D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_ENABLE_1_VREGMEM2_EN, EFalse);
	return WriteShadows(KPasicModel4Writes, sizeof(KPasicModel4Writes));
}

static TInt SetUpModel5() {
	SeedShadows(KPasicModel5Shadows, sizeof(KPasicModel5Shadows) / sizeof(KPasicModel5Shadows[0]));
	return WriteShadows(KPasicModel5Writes, sizeof(KPasicModel5Writes));
}

static TInt SetUpModel6() {
	SeedShadows(KPasicModel5Shadows, sizeof(KPasicModel5Shadows) / sizeof(KPasicModel5Shadows[0]));
	PasicShadow[D1094XX_LIGHT_CONTROL] = KPasicModel6LightControl;
	memclr(&PasicShadow[D1094XX_LED_PATTERN_1], KPasicLedPatternCount);
	if (PasicModel->iPasicVregmem2Off)
		SetShadowBits(D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_ENABLE_1_VREGMEM2_EN, EFalse);
	TInt r = WriteShadows(KPasicModel5Writes, sizeof(KPasicModel5Writes));
	if (r != KErrNone || PasicFamily != EPasicFamilyMozart6)
		return r;
	return WriteChip(D1094XX_LED_PATTERN_1, &PasicShadow[D1094XX_LED_PATTERN_1], KPasicLedPatternCount);
}

static TInt SetUpFamily() {
	switch (PasicFamily) {
		case EPasicFamilyMozart4:
		case EPasicFamilyTwigo4:
			return SetUpModel4();
		case EPasicFamilyMozart5:
		case EPasicFamilyTwigo5:
			return SetUpModel5();
		case EPasicFamilyMozart6:
		case EPasicFamilyTwigo6:
			return SetUpModel6();
		default:
			return KErrNone;
	}
}

static TInt Identify() {
	TInt r = ReadChip(D1094XX_IDENTIFICATION, PasicShadow[D1094XX_IDENTIFICATION]);
	if (r != KErrNone)
		return r;
	TUint8 identification = PasicShadow[D1094XX_IDENTIFICATION];
	PasicFamily = DecodeFamily(identification);
	PasicRevision = (identification & D1094XX_IDENTIFICATION_REVISION) >> D1094XX_IDENTIFICATION_REVISION_SHIFT;
	Kern::Printf("PASIC: identification %02X, family %d, revision %d", identification, PasicFamily, PasicRevision);
	return KErrNone;
}

static TInt SetUp() {
	SeedShadows(KPasicResetShadows, sizeof(KPasicResetShadows) / sizeof(KPasicResetShadows[0]));
	TInt r = Identify();
	if (r != KErrNone)
		return r;
	r = WriteChip(D1094XX_IRQ_MASK_1, &PasicShadow[D1094XX_IRQ_MASK_1], 2);
	if (r != KErrNone)
		return r;
	r = WriteShadows(KPasicAudioWrites, sizeof(KPasicAudioWrites));
	if (r != KErrNone)
		return r;

	if (PasicFamily == EPasicFamilyMozart4 && PasicRevision < 4)
		PasicShadow[D1094XX_AUDIO_CONTROL_2] = 0;
	r = SetUpFamily();
	if (r != KErrNone)
		return r;
	r = ReadChip(D1094XX_IRQ_STATUS_1, PasicShadow[D1094XX_IRQ_STATUS_1]);
	if (r != KErrNone)
		return r;
	return ReadChip(D1094XX_IRQ_STATUS_2, PasicShadow[D1094XX_IRQ_STATUS_2]);
}

// The level field is written only when the supply is switched on; the enable bit is always written
static TInt SetLevelAndEnable(
	TUint aLevelRegister,
	TUint8 aLevelMask,
	TUint8 aLevel,
	TUint aEnableRegister,
	TUint8 aEnableMask,
	TBool aEnable
) {
	SetShadowBits(aEnableRegister, aEnableMask, aEnable);
	if (aEnable) {
		SetShadowField(aLevelRegister, aLevelMask, aLevel);
		TInt r = WriteShadow(aLevelRegister);
		if (r != KErrNone)
			return r;
	}
	return WriteShadow(aEnableRegister);
}

static TInt SetModeAndEnable(TUint8 aModeMask, TInt aClearCode, TInt aSetCode, TUint8 aEnableMask, TInt aCode) {
	if (aCode != 0 && aCode != aClearCode && aCode != aSetCode)
		return KErrArgument;
	SetShadowBits(D1094XX_SUPPLY_ENABLE_1, aEnableMask, aCode != 0);
	if (aCode != 0) {
		TBool set = aCode == aSetCode;
		TInt r = ChangeBits(D1094XX_SUPPLY_VOLTAGE_2, set ? 0 : aModeMask, set ? aModeMask : 0);
		if (r != KErrNone)
			return r;
	}
	return WriteShadow(D1094XX_SUPPLY_ENABLE_1);
}

static TInt SetRfSupply(TUint8 aLevelMask, TInt aShift, TInt aCode0, TUint8 aEnableMask, TInt aCode) {
	TUint8 level;
	if (aCode == 8)
		level = 1;
	else if (aCode == 9)
		level = 2;
	else if (aCode == 0 || aCode == aCode0)
		level = 0;
	else
		return KErrArgument;
	return SetLevelAndEnable(D1094XX_SUPPLY_VOLTAGE_3, aLevelMask, level << aShift, D1094XX_SUPPLY_ENABLE_3, aEnableMask,
		aCode != 0);
}

static TInt SetVoltage(TPasicSupply aSupply, TInt aCode) {
	switch (aSupply) {
		case EPasicVreg1:
			if (aCode != 0 && aCode != 7 && aCode != 10)
				return KErrArgument;
			return SetLevelAndEnable(D1094XX_SUPPLY_VOLTAGE_1, D1094XX_SUPPLY_VOLTAGE_1_VREG1,
				aCode == 10 ? D1094XX_SUPPLY_VOLTAGE_1_VREG1 : 0, D1094XX_SUPPLY_ENABLE_1,
				D1094XX_SUPPLY_ENABLE_1_VREG1_EN, aCode != 0);
		case EPasicVreg2bLevel:
			if (aCode < 0 || aCode > 3)
				return KErrArgument;
			if (aCode != 0) {
				SetShadowField(D1094XX_SUPPLY_VOLTAGE_1, D1094XX_SUPPLY_VOLTAGE_1_VREG2B,
					aCode << D1094XX_SUPPLY_VOLTAGE_1_VREG2B_SHIFT);
			}
			return WriteShadow(D1094XX_SUPPLY_VOLTAGE_1);
		case EPasicVreg2b:
			if (aCode < 0 || aCode > 3)
				return KErrArgument;
			return SetLevelAndEnable(D1094XX_SUPPLY_VOLTAGE_1, D1094XX_SUPPLY_VOLTAGE_1_VREG2B,
				aCode << D1094XX_SUPPLY_VOLTAGE_1_VREG2B_SHIFT, D1094XX_SUPPLY_ENABLE_1,
				D1094XX_SUPPLY_ENABLE_1_VREG2B_EN, aCode != 0);
		case EPasicVreg2a:
			if (aCode < 1 || aCode > 3)
				return KErrArgument;
			SetShadowField(D1094XX_SUPPLY_VOLTAGE_1, D1094XX_SUPPLY_VOLTAGE_1_VREG2A,
				aCode << D1094XX_SUPPLY_VOLTAGE_1_VREG2A_SHIFT);
			return WriteShadow(D1094XX_SUPPLY_VOLTAGE_1);
		case EPasicVreg3:
			if (aCode != 6 && aCode != 7)
				return KErrArgument;
			return SetEnableBits(D1094XX_SUPPLY_VOLTAGE_1, D1094XX_SUPPLY_VOLTAGE_1_VREG3, aCode == 7);
		case EPasicVaudregA:
			return SetEnableBits(D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_ENABLE_1_VAUDREGA_EN, aCode != 0);
		case EPasicVaudregB:
			return SetEnableBits(D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_ENABLE_1_VAUDREGB_EN, aCode != 0);
		case EPasicVregmem1:
			return SetModeAndEnable(D1094XX_SUPPLY_VOLTAGE_2_VREGMEM1, 4, 6, D1094XX_SUPPLY_ENABLE_1_VREGMEM1_EN,
				aCode);
		case EPasicVregmem2:
			return SetEnableBits(D1094XX_SUPPLY_ENABLE_1, D1094XX_SUPPLY_ENABLE_1_VREGMEM2_EN, aCode != 0);
		case EPasicVsimregA:
			return SetModeAndEnable(D1094XX_SUPPLY_VOLTAGE_2_VSIMREGA, 4, 10, D1094XX_SUPPLY_ENABLE_1_VSIMREGA_EN,
				aCode);
		case EPasicVsimregB:
			return SetModeAndEnable(D1094XX_SUPPLY_VOLTAGE_2_VSIMREGB, 4, 10, D1094XX_SUPPLY_ENABLE_1_VSIMREGB_EN,
				aCode);
		case EPasicVrf1:
			return SetRfSupply(D1094XX_SUPPLY_VOLTAGE_3_VRF1, D1094XX_SUPPLY_VOLTAGE_3_VRF1_SHIFT, 6,
				D1094XX_SUPPLY_ENABLE_3_VRF1_EN, aCode);
		case EPasicVrf2:
			return SetRfSupply(D1094XX_SUPPLY_VOLTAGE_3_VRF2, D1094XX_SUPPLY_VOLTAGE_3_VRF2_SHIFT, 3,
				D1094XX_SUPPLY_ENABLE_3_VRF2_EN, aCode);
		case EPasicVrf3:
			return SetRfSupply(D1094XX_SUPPLY_VOLTAGE_3_VRF3, D1094XX_SUPPLY_VOLTAGE_3_VRF3_SHIFT, 4,
				D1094XX_SUPPLY_ENABLE_3_VRF3_EN, aCode);
		case EPasicVboost:
			if (PasicModel->iVboostTopology == EVboostLightControl)
				return SetEnableBits(D1094XX_LIGHT_CONTROL, D1094XX_LIGHT_CONTROL_LED2_EN, aCode != 0);
			return SetEnableBits(D1094XX_SUPPLY_ENABLE_2, D1094XX_SUPPLY_ENABLE_2_VBOOST_EN, aCode != 0);
		case EPasicVregusb:
			return SetEnableBits(D1094XX_SUPPLY_ENABLE_2, D1094XX_SUPPLY_ENABLE_2_VREGUSB_EN, aCode != 0);
		case EPasicUsbHs1:
			return SetEnableBits(D1094XX_SUPPLY_ENABLE_2, D1094XX_SUPPLY_ENABLE_2_USBHS1_EN, aCode != 0);
		case EPasicMicBias:
			if (IsModel4LegacyRevision(2))
				return SetEnableBits(D1094XX_SUPPLY_ENABLE_2, D1094XX_SUPPLY_ENABLE_2_MICBIAS_EN, aCode != 0);
			return SetEnableBits(D1094XX_SWITCH_MUX_2, D1094XX_SWITCH_MUX_2_MICBIAS_EN, aCode != 0);
		default:
			return KErrArgument;
	}
}

static TInt SetLightControl(TBool aLed1, TBool aLed2, TBool aLed3) {
	SetShadowBits(D1094XX_LIGHT_ENABLE, D1094XX_LIGHT_ENABLE_LED1_EN, aLed1);
	SetShadowBits(D1094XX_LIGHT_ENABLE, D1094XX_LIGHT_ENABLE_LED2_EN, aLed2);
	SetShadowBits(D1094XX_LIGHT_ENABLE, D1094XX_LIGHT_ENABLE_LED3_EN, aLed3);
	return WriteShadow(D1094XX_LIGHT_ENABLE);
}

static TInt SetLight(TInt aChannel, TInt aPercent) {
	if (aPercent < 0 || aPercent > 100)
		return KErrArgument;
	TUint reg;
	if (aChannel == 1)
		reg = D1094XX_LIGHT_PWM1;
	else if (aChannel == 2)
		reg = D1094XX_LIGHT_PWM2;
	else
		return KErrArgument;
	PasicShadow[reg] = aPercent * KLightRawMax / 100;
	return WriteShadow(reg);
}

static TInt SetVibra(TInt aLevel) {
	if (aLevel == KVibraFullDrive)
		PasicShadow[D1094XX_VIBRA] = KVibraFullDriveRaw;
	else if (aLevel >= 0 && aLevel <= 100)
		PasicShadow[D1094XX_VIBRA] = aLevel * KVibraRawMax / 100;
	else
		return KErrArgument;
	return WriteShadow(D1094XX_VIBRA);
}

static TInt PowerOff() {
	PasicShadow[D1094XX_POWER] |= D1094XX_POWER_POWEROFF;
	return WriteShadow(D1094XX_POWER);
}

// The lights run from a boost converter; the firmware pulses LED2_EN of LIGHT_ENABLE while it enables VBOOST
static TInt StartLightBoost() {
	TUint8 lights = PasicShadow[D1094XX_LIGHT_ENABLE];
	TBool led1 = lights & D1094XX_LIGHT_ENABLE_LED1_EN;
	TBool led3 = lights & D1094XX_LIGHT_ENABLE_LED3_EN;
	TInt r = SetLightControl(led1, ETrue, led3);
	if (r != KErrNone)
		return r;
	r = SetVoltage(EPasicVboost, KVboostOnCode);
	if (r != KErrNone)
		return r;
	NKern::Sleep(NKern::TimerTicks(KLightBoostSettleMs));
	r = SetLightControl(led1, EFalse, led3);
	if (r != KErrNone)
		return r;
	LightBoostOn = ETrue;
	return KErrNone;
}

static TInt StopLightBoostWhenDark() {
	if (PasicShadow[D1094XX_LIGHT_PWM1] != 0 || PasicShadow[D1094XX_LIGHT_PWM2] != 0)
		return KErrNone;
	LightBoostOn = EFalse;
	return SetVoltage(EPasicVboost, 0);
}

static TInt SetBoostedLight(TInt aChannel, TInt aPercent) {
	if (aPercent == 0) {
		TInt r = SetLight(aChannel, 0);
		if (r != KErrNone || !LightBoostOn)
			return r;
		return StopLightBoostWhenDark();
	}
	if (!LightBoostOn && PasicModel->iLightBoostBeforeLevel) {
		TInt r = StartLightBoost();
		if (r != KErrNone)
			return r;
		NKern::Sleep(NKern::TimerTicks(KLightBoostSettleMs));
	}
	TInt r = SetLight(aChannel, aPercent);
	if (r != KErrNone || LightBoostOn)
		return r;
	return StartLightBoost();
}

EXPORT_C TInt Pmic::SetLight(TLight aLight, TInt aPercent) {
	TPasicLock lock;
	return SetBoostedLight(aLight == EDisplayLight ? 1 : 2, aPercent);
}

EXPORT_C TInt Pmic::SetVibra(TInt aPercent) {
	if (aPercent < 0 || aPercent > 100)
		return KErrArgument;
	TPasicLock lock;
	return ::SetVibra(aPercent);
}

EXPORT_C void Pmic::PowerOff() {
	TPasicLock lock;
	::PowerOff();
}

EXPORT_C TInt Pasic::SetVoltage(TPasicSupply aSupply, TInt aCode) {
	TPasicLock lock;
	return ::SetVoltage(aSupply, aCode);
}

EXPORT_C TInt Pasic::SetRegister(TUint aRegister, TUint8 aValue) {
	if (aRegister >= KPasicShadowCount)
		return KErrArgument;
	TPasicLock lock;
	if (aRegister == D1094XX_LIGHT_CONTROL || (aRegister >= D1094XX_LED_PATTERN_1 && aRegister <= D1094XX_LED_PATTERN_5))
		PasicSliMode = KErrNotReady;
	if (IsChangedBitwise(aRegister)) {
		TUint8 changeable = ~FixedBits(aRegister);
		return ChangeBits(aRegister, ~aValue & changeable, aValue & changeable);
	}
	PasicShadow[aRegister] = aValue;
	return WriteShadow(aRegister);
}

EXPORT_C TUint8 Pasic::Register(TUint aRegister) {
	return aRegister < KPasicShadowCount ? PasicShadow[aRegister] : 0;
}

EXPORT_C TInt Pasic::SetLightControl(TBool aLed1, TBool aLed2, TBool aLed3) {
	TPasicLock lock;
	return ::SetLightControl(aLed1, aLed2, aLed3);
}

EXPORT_C TInt Pasic::SetLight(TInt aChannel, TInt aPercent) {
	TPasicLock lock;
	return ::SetLight(aChannel, aPercent);
}

EXPORT_C TInt Pasic::SetLightMaster(TBool aEnable) {
	TUint8 mask = IsModel4LegacyRevision(7) ? KLightMasterLegacyMask : KLightMasterMask;
	TPasicLock lock;
	SetShadowField(D1094XX_LIGHT_CONTROL, KLightMasterMask, aEnable ? mask : 0);
	return WriteShadow(D1094XX_LIGHT_CONTROL);
}

EXPORT_C TInt Pasic::SetVibra(TInt aLevel) {
	TPasicLock lock;
	return ::SetVibra(aLevel);
}

EXPORT_C TInt Pasic::SetSliMode(TInt aMode) {
	NKern::Sleep(NKern::TimerTicks(KSliModeSettleMs));
	if (PasicFamily != EPasicFamilyMozart6 && PasicFamily != EPasicFamilyTwigo6)
		return KErrNotSupported;
	TPasicLock lock;
	if (aMode < 0 || aMode > KSliModeKeep)
		return KErrArgument;
	if (aMode == PasicSliMode || aMode == KSliModeKeep)
		return KErrNone;

	SetShadowField(D1094XX_LIGHT_CONTROL, D1094XX_LIGHT_CONTROL_LED1_EN | D1094XX_LIGHT_CONTROL_LED_PATTERN_EN,
		KSliModeLightControl[aMode]);
	memcpy(&PasicShadow[D1094XX_LED_PATTERN_1], KSliModePatterns[aMode], KPasicLedPatternCount);
	TInt r = WriteShadow(D1094XX_LIGHT_CONTROL);
	for (TUint reg = D1094XX_LED_PATTERN_1; r == KErrNone && reg <= D1094XX_LED_PATTERN_5; ++reg)
		r = WriteShadow(reg);
	PasicSliMode = r == KErrNone ? aMode : KErrNotReady;
	return r;
}

EXPORT_C TInt Pasic::SetOutportMode(TInt aMode) {
	if (aMode < 0 || aMode > KOutportModeMax)
		return KErrArgument;
	TPasicLock lock;
	SetShadowField(D1094XX_OUTPORT_CONTROL, D1094XX_OUTPORT_CONTROL_MODE,
		aMode << D1094XX_OUTPORT_CONTROL_MODE_SHIFT);
	return WriteShadow(D1094XX_OUTPORT_CONTROL);
}

EXPORT_C TInt Pasic::SetControlOutput(TPasicControlOutput aOutput, TBool aHigh) {
	TPasicLock lock;
	switch (aOutput) {
		case EPasicOutport:
			return SetEnableBits(D1094XX_OUTPORT_CONTROL, D1094XX_OUTPORT_CONTROL_LEVEL, aHigh);
		case EPasicLightControl0:
			PasicSliMode = KErrNotReady;
			return SetEnableBits(D1094XX_LIGHT_CONTROL, D1094XX_LIGHT_CONTROL_LED1_EN, aHigh);
		case EPasicLightControl2:
			if (PasicModel->iVboostTopology == EVboostLightControl)
				return KErrInUse;
			return SetEnableBits(D1094XX_LIGHT_CONTROL, D1094XX_LIGHT_CONTROL_LED2_EN, aHigh);
		default:
			return KErrArgument;
	}
}

EXPORT_C TInt Pasic::SetWatchdogTimeout(TInt aSeconds) {
	TUint8 time;
	switch (aSeconds) {
		case 6:
			time = D1094XX_POWER_WDT_TIME_6S;
			break;
		case 12:
			time = D1094XX_POWER_WDT_TIME_12S;
			break;
		case 24:
			time = D1094XX_POWER_WDT_TIME_24S;
			break;
		default:
			time = D1094XX_POWER_WDT_TIME_3S;
			break;
	}
	TPasicLock lock;
	SetShadowField(D1094XX_POWER, D1094XX_POWER_WDT_TIME, time << D1094XX_POWER_WDT_TIME_SHIFT);
	return WriteShadow(D1094XX_POWER);
}

static TPasicTurnoffReason DecodeTurnoffReason(TUint8 aRaw) {
	switch (aRaw) {
		case 0x00:
			return EPasicNoReasonStored;
		case D1094XX_TURNOFF_REASON_VBATT_OV:
			return EPasicOvervoltageVbatt;
		case D1094XX_TURNOFF_REASON_WATCHDOG_LATE:
			return EPasicWatchdogMaxTime;
		case D1094XX_TURNOFF_REASON_WATCHDOG_EARLY:
			return EPasicWatchdogMinTime;
		case D1094XX_TURNOFF_REASON_POWEROFF:
			return EPasicShutdownByRegister;
		case D1094XX_TURNOFF_REASON_UV_VREG1:
			return EPasicUndervoltageReg1;
		case D1094XX_TURNOFF_REASON_UV_VREG2A:
			return EPasicUndervoltageReg2a;
		case D1094XX_TURNOFF_REASON_UV_VREG3:
			return EPasicUndervoltageReg3;
		default:
			return (aRaw & D1094XX_TURNOFF_REASON_POWEROFF) ? EPasicShutdownByRegister : EPasicUndervoltageVbatt;
	}
}

EXPORT_C TInt Pasic::ReadTurnoffReason(TPasicTurnoffReason& aReason) {
	TUint8 raw;
	{
		TPasicLock lock;
		TInt r = ReadChip(D1094XX_TURNOFF_REASON, PasicShadow[D1094XX_TURNOFF_REASON]);
		if (r != KErrNone)
			return r;
		raw = PasicShadow[D1094XX_TURNOFF_REASON];
	}
	aReason = DecodeTurnoffReason(raw);
	Kern::Printf("PASIC: TURNOFF_REASON %02x", raw);
	return KErrNone;
}

EXPORT_C TInt Pasic::ReadChargerPresent(TBool& aPresent) {
	TPasicLock lock;
	TInt r = ReadChip(D1094XX_IRQ_STATUS_1, PasicShadow[D1094XX_IRQ_STATUS_1]);
	if (r == KErrNone)
		aPresent = (PasicShadow[D1094XX_IRQ_STATUS_1] & D1094XX_IRQ_STATUS_1_CHARGER) != 0;
	return r;
}

EXPORT_C TInt Pasic::ReadUsbPresent(TBool& aPresent) {
	TPasicLock lock;
	TInt r = ReadChip(D1094XX_IRQ_STATUS_2, PasicShadow[D1094XX_IRQ_STATUS_2]);
	if (r == KErrNone)
		aPresent = (PasicShadow[D1094XX_IRQ_STATUS_2] & D1094XX_IRQ_STATUS_2_USB_PRESENT) != 0;
	return r;
}

EXPORT_C TInt Pasic::PowerOff() {
	TPasicLock lock;
	return ::PowerOff();
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = Kern::MutexCreate(PasicLock, KPasicMutexName, KPasicMutexOrder);
	if (r != KErrNone)
		return r;
	PasicModel = static_cast<SiemensBoard*>(Arch::TheAsic())->iModel;
	TPasicLock lock;
	return SetUp();
}

static TInt WriteAudioRegister(TUint aRegister, TUint8 aValue) {
	TInt r = WriteChip(aRegister, &aValue, 1);
	if (r == KErrNone)
		PasicShadow[aRegister] = aValue;
	return r;
}

EXPORT_C TInt Pasic::SetSampleRate(TPasicConverter aConverter, TInt aCode) {
	if (aCode < 0 || aCode > 8)
		return KErrArgument;
	TPasicLock lock;
	TUint8 value = PasicShadow[D1094XX_SAMPLE_RATE];
	if (aConverter == EPasicAdc) {
		value = (value & ~D1094XX_SAMPLE_RATE_ADC) | (aCode << D1094XX_SAMPLE_RATE_ADC_SHIFT);
	} else if (aConverter == EPasicDac) {
		value = (value & ~D1094XX_SAMPLE_RATE_DAC) | (aCode << D1094XX_SAMPLE_RATE_DAC_SHIFT);
	} else {
		return KErrArgument;
	}
	return WriteAudioRegister(D1094XX_SAMPLE_RATE, value);
}

EXPORT_C TInt Pasic::SetAudioMux(TInt aPath, TUint8 aValue) {
	static const TUint8 KSwitchMux[] = {
		D1094XX_SWITCH_MUX_1, D1094XX_SWITCH_MUX_2, D1094XX_SWITCH_MUX_3,
		D1094XX_SWITCH_MUX_4, D1094XX_SWITCH_MUX_5
	};
	if (aPath < 1 || aPath > 5)
		return KErrArgument;
	TPasicLock lock;
	TUint8 reg = KSwitchMux[aPath - 1];
	if (aPath == 2)
		aValue = (aValue & D1094XX_SWITCH_MUX_2_VALUE) | (PasicShadow[reg] & D1094XX_SWITCH_MUX_2_MICBIAS_EN);
	if (aPath == 5 && PasicFamily < EPasicFamilyMozart5)
		aValue &= 0x3f;
	PasicShadow[reg] = aValue;
	return WriteShadow(reg);
}

EXPORT_C TInt Pasic::ControlPushPullAmplifier(TInt aPath, TInt aEnable, TInt aSource) {
	if (aPath < 10 || aPath > 15 || aSource < 0 || aSource > 8)
		return KErrArgument;
	if (aPath >= 14)
		return SetRegister(aPath == 14 ? D1094XX_PP_ROUTE_1 : D1094XX_PP_ROUTE_2, aSource);
	if (aEnable == 1 && (aSource & 1))
		return KErrArgument;

	TPasicLock lock;
	TUint8 reg = aPath < 12 ? D1094XX_PP_AMPLIFIER_1 : D1094XX_PP_AMPLIFIER_2;
	TInt shift = (aPath & 1) * 4;
	if (aEnable == 1) {
		SetShadowField(reg, 0xf << shift, (8 | (aSource >> 1)) << shift);
	} else {
		PasicShadow[reg] &= ~(8 << shift);
	}
	return WriteShadow(reg);
}

EXPORT_C TInt Pasic::KeyClick(TUint8 aGain, TUint8 aLevel, TUint8 aModulation, TUint8 aDuration) {
	if (aGain >= 58 || aLevel >= 4 || aModulation >= 4 || aDuration >= 32)
		return KErrArgument;
	TPasicLock lock;
	const TUint gain = D1094XX_AMPLIFIER_GAIN_2;
	const TUint tone = D1094XX_TONE_CONTROL;
	const TUint mono = D1094XX_MONO_CONTROL;
	TUint8 level = aLevel << D1094XX_AMPLIFIER_GAIN_2_TONE_LEVEL_SHIFT;
	TUint8 control = aDuration | (aModulation << D1094XX_TONE_CONTROL_MODULATION_SHIFT);
	if (!(PasicShadow[mono] & D1094XX_MONO_CONTROL_KEY_CLICK_EN) ||
		(PasicShadow[gain] & D1094XX_AMPLIFIER_GAIN_2_TONE_LEVEL) != level || PasicShadow[tone] != control) {
		TUint8 initial = (PasicShadow[gain] & D1094XX_AMPLIFIER_GAIN_2_GAIN) | level;
		TInt r = WriteAudioRegister(gain, initial);
		if (r != KErrNone)
			return r;
		r = WriteAudioRegister(tone, control);
		if (r != KErrNone)
			return r;
	}
	TInt r = WriteAudioRegister(mono, PasicShadow[mono] | D1094XX_MONO_CONTROL_KEY_CLICK_EN);
	if (r != KErrNone)
		return r;
	return WriteAudioRegister(gain, level | aGain);
}
