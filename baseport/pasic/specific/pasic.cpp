#include <kernel/kernel.h>
#include <drivers/iic.h>
#include <drivers/iic_channel.h>
#include <pasic.h>
#include <D1094XX.h>

const TInt KPasicI2cChannel = 0;
const TInt KPasicI2cTimeoutMs = 100;
const TInt KPasicI2cGranularity = 8;
const TUint8 KPasicMutexOrder = KMutexOrdGeneral0;
_LIT(KPasicMutexName, "Pasic");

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

static const TPasicRegisterValue KPasicModel4Setup[] = {
	{D1094XX_SUPPLY_ENABLE_2, 0x01},
	{D1094XX_SUPPLY_ENABLE_1, 0x0D},
	{D1094XX_RF_ENABLE, 0x00},
	{D1094XX_SUPPLY_CONTROL_1, 0xB7},
	{D1094XX_LIGHT_CONTROL, 0x01},
};

static const TPasicRegisterValue KPasicModel5Setup[] = {
	{D1094XX_SUPPLY_ENABLE_1, 0x0D},
	{D1094XX_RF_VOLTAGE, 0x12},
	{D1094XX_LIGHT_ENABLE, 0x07},
	{D1094XX_LIGHT_CONTROL, 0x3A},
};

static const TPasicRegisterValue KPasicModel6Setup[] = {
	{D1094XX_SUPPLY_ENABLE_1, 0x0D},
	{D1094XX_RF_VOLTAGE, 0x12},
	{D1094XX_LIGHT_ENABLE, 0x07},
	{D1094XX_LIGHT_CONTROL, 0xBA},
};

static const TPasicRegisterValue KPasicMozart6Setup[] = {
	{D1094XX_LED_PATTERN_1, 0x00},
	{D1094XX_LED_PATTERN_2, 0x00},
	{D1094XX_LED_PATTERN_3, 0x00},
	{D1094XX_LED_PATTERN_4, 0x00},
	{D1094XX_LED_PATTERN_5, 0x00},
};

static DMutex* PasicLock;

static TInt PasicBusId() {
	TInt busId = 0;
	SET_BUS_TYPE(busId, DIicBusChannel::EI2c);
	SET_CHAN_NUM(busId, KPasicI2cChannel);
	SET_SLAVE_ADDR(busId, D1094XX_I2C_ADDR);
	return busId;
}

static TInt PasicTransfer(TIicBusTransfer& aFirstTransfer) {
	TConfigI2cBufV01 header;
	header().iAddrType = EI2cAddr7Bit;
	header().iClkSpeedHz = 0;
	header().iEndianness = ELittleEndian;
	header().iTimeoutPeriod = KPasicI2cTimeoutMs;
	TIicBusTransaction transaction(&header, &aFirstTransfer);
	return IicBus::QueueTransaction(PasicBusId(), &transaction);
}

static TInt PasicRead(TUint aRegister, TUint8& aValue) {
	TBuf8<1> address;
	address.Append(aRegister);
	TBuf8<1> value;
	value.SetLength(1);
	TIicBusTransfer readValue(TIicBusTransfer::EMasterRead, KPasicI2cGranularity, &value);
	TIicBusTransfer writeAddress(TIicBusTransfer::EMasterWrite, KPasicI2cGranularity, &address);
	writeAddress.LinkAfter(&readValue);
	TInt r = PasicTransfer(writeAddress);
	if (r == KErrNone)
		aValue = value[0];
	return r;
}

static TInt PasicWrite(TUint aRegister, TUint8 aValue) {
	TBuf8<2> data;
	data.Append(aRegister);
	data.Append(aValue);
	TIicBusTransfer write(TIicBusTransfer::EMasterWrite, KPasicI2cGranularity, &data);
	return PasicTransfer(write);
}

EXPORT_C TInt Pasic::ReadRegister(TUint aRegister, TUint8& aValue) {
	Kern::MutexWait(*PasicLock);
	TInt r = PasicRead(aRegister, aValue);
	Kern::MutexSignal(*PasicLock);
	return r;
}

EXPORT_C TInt Pasic::WriteRegister(TUint aRegister, TUint8 aValue) {
	Kern::MutexWait(*PasicLock);
	TInt r = PasicWrite(aRegister, aValue);
	Kern::MutexSignal(*PasicLock);
	return r;
}

EXPORT_C TInt Pasic::ModifyRegister(TUint aRegister, TUint8 aClearMask, TUint8 aSetMask) {
	Kern::MutexWait(*PasicLock);
	TUint8 value;
	TInt r = PasicRead(aRegister, value);
	if (r == KErrNone)
		r = PasicWrite(aRegister, (value & ~aClearMask) | aSetMask);
	Kern::MutexSignal(*PasicLock);
	return r;
}

static TPasicFamily PasicDecodeFamily(TUint8 aIdentification) {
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

template <TInt N> static TInt PasicWriteSetup(const TPasicRegisterValue (&aSetup)[N]) {
	for (TInt i = 0; i < N; ++i) {
		TInt r = PasicWrite(aSetup[i].iRegister, aSetup[i].iValue);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

static TInt PasicSetUp() {
	TUint8 identification;
	TInt r = PasicRead(D1094XX_IDENTIFICATION, identification);
	if (r != KErrNone)
		return r;

	switch (PasicDecodeFamily(identification)) {
		case EPasicFamilyMozart4:
		case EPasicFamilyTwigo4:
			return PasicWriteSetup(KPasicModel4Setup);
		case EPasicFamilyMozart5:
		case EPasicFamilyTwigo5:
			return PasicWriteSetup(KPasicModel5Setup);
		case EPasicFamilyMozart6:
			r = PasicWriteSetup(KPasicModel6Setup);
			if (r != KErrNone)
				return r;
			return PasicWriteSetup(KPasicMozart6Setup);
		case EPasicFamilyTwigo6:
			return PasicWriteSetup(KPasicModel6Setup);
		default:
			return KErrNotSupported;
	}
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = Kern::MutexCreate(PasicLock, KPasicMutexName, KPasicMutexOrder);
	if (r != KErrNone)
		return r;
	return PasicSetUp();
}
