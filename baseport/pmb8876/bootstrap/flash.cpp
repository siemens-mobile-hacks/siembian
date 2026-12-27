#include "ebu.h"

const TUint32 KFlashChipSelects[KMaxFlashChips] = {0, 2, 3};
const TUint32 KMaxWindowLog2 = 26;
const TUint32 KMinWindowLog2 = 20;
const TUint32 KAsyncMultiplier = 4;

// CFI (JESD68) words
const TUint32 KCfiQueryAddress = 0x555;
const TUint32 KCfiQry = 0x10;
const TUint32 KCfiCommandSet = 0x13;
const TUint32 KCfiDeviceSize = 0x27;
const TUint32 KCfiSignature = 0x595251;
const TUint32 KCommandSetAmd = 0x0002;

const TUint32 KAmdDevice2 = 0x0E;
const TUint32 KAmdUnlock1Address = 0x555;
const TUint32 KAmdUnlock2Address = 0x2AA;

enum TFlashCommand {
	EFlashQueryCfi = 0x98,
	EFlashReadIdentifier = 0x90,
	EIntelReadArray = 0xFF,
	EIntelConfigurationSetup = 0x60,
	EIntelConfigurationConfirm = 0x03,
	EAmdReset = 0xF0,
	EAmdUnlock1 = 0xAA,
	EAmdUnlock2 = 0x55,
	EAmdSetConfiguration = 0xD0
};

struct TAsyncTimings {
	TUint32 iReadNs;
	TUint32 iWritePulseNs;
	TUint32 iRecoveryNs;
};

// iBfCon and iConfiguration are the mode bits without the fields that follow from the clock and the latency
struct TBurstTimings {
	TUint32 iCycleNs;
	TUint32 iAccessNs;
	TUint32 iAddressNs;
	TUint32 iCommandDelayNs;
	TUint32 iReadWaitNs;
	TUint32 iWriteWaitNs;
	TUint32 iRecoveryNs;
	TUint32 iBfCon;
	TUint32 iConfiguration;
	TUint32 iLatencyOffset;
};

enum TFlashMode {
	EModeM18,
	EModeL18,
	EModeWsN,
	EModeLv18Data,
	EModeUnknown
};

struct TFlashType {
	TUint32 iManufacturer;
	TUint32 iDevice;
	TFlashMode iMode;
};

const TUint32 KConfigurationLatencyShift = 11;
const TUint32 KBurstBfCon = (4 << EBU_BFCON_DTALTNCY_SHIFT) | EBU_BFCON_FDBKEN | EBU_BFCON_DBA0 |
	EBU_BFCON_BFCMSEL | EBU_BFCON_FETBLEN0_8;
const TUint32 KBurstBusCon = EBU_BUSCON_WRITE | EBU_BUSCON_AGEN_BURST_FLASH_0 | EBU_BUSCON_WAIT_SYNC |
	EBU_BUSCON_PORTW_16BIT | EBU_BUSCON_BCGEN_CONTROL | EBU_BUSCON_DLOAD | EBU_BUSCON_CTYPE | EBU_BUSCON_AALIGN;
const TUint32 KAsyncBusCon = EBU_BUSCON_PORTW_16BIT | EBU_BUSCON_BCGEN_CONTROL | EBU_BUSCON_DLOAD |
	EBU_BUSCON_CMULT_4 | EBU_BUSCON_CTYPE_MULTIPLEXED | EBU_BUSCON_AALIGN;

// The slowest values of the known chips and 30 %: the 170 ns read and the 27 ns bus release of the LV18 data die,
// the 50 ns write pulse of L18 and LV18
const TAsyncTimings KSlowTimings = {221, 67, 38};
const TAsyncTimings KLv18DataTimings = {192, 67, 19};

// The settings of the phone firmware for a 104 MHz EBU
const TBurstTimings KBurstTimings[] = {
	{9, 96, 19, 57, 28, 38, 19, KBurstBfCon, 0x0003, 0},
	{19, 76, 19, 38, 38, 38, 19, KBurstBfCon | EBU_BFCON_EBSE0, 0x00C3, 0},
	{19, 96, 19, 28, 48, 28, 19, KBurstBfCon | EBU_BFCON_EBSE0, 0x07CB, 2},
};

const TFlashType KFlashTypes[] = {
	{0x0089, 0x887E, EModeM18},
	{0x0020, 0x8819, EModeM18},
	{0x0089, 0x880D, EModeL18},
	{0x0020, 0x880D, EModeL18},
	{0x0089, 0x8819, EModeLv18Data},
	{0x0089, 0x881C, EModeLv18Data},
	{0x0001, 0x227E2230, EModeWsN},
};

static void SetRegion(TUint32 aRegion, TUint32 aAddrSel, TUint32 aBusCon, TUint32 aBusAp) {
	if (aRegion == KEmuRegion) {
		EBU_EMUBAP = aBusAp;
		EBU_EMUBC = aBusCon;
		EBU_EMUAS = aAddrSel;
	} else {
		EBU_BUSAP(aRegion) = aBusAp;
		EBU_BUSCON(aRegion) = aBusCon;
		EBU_ADDRSEL(aRegion) = aAddrSel;
	}
}

// Two address cycles, then the command delay and the multiplied wait states share the rest of the read
static TUint32 AsyncBusAp(const TAsyncTimings& aTimings) {
	const TUint32 addressClocks = 2;
	TUint32 read = NsToClocks(aTimings.iReadNs, KHwEbuHz) - addressClocks;
	TUint32 recovery = NsToClocks(aTimings.iRecoveryNs, KHwEbuHz);
	TUint32 turnaround = (recovery + KAsyncMultiplier - 1) / KAsyncMultiplier;
	return (addressClocks << EBU_BUSAP_ADDRC_SHIFT) |
		((read % KAsyncMultiplier) << EBU_BUSAP_CMDDELAY_SHIFT) |
		((read / KAsyncMultiplier) << EBU_BUSAP_WAITRDC_SHIFT) |
		(NsToClocks(aTimings.iWritePulseNs, KHwEbuHz) << EBU_BUSAP_WAITWRC_SHIFT) |
		(1 << EBU_BUSAP_BURSTC_SHIFT) |
		(1 << EBU_BUSAP_DATAC_SHIFT) |
		(recovery << EBU_BUSAP_RDRECOVC_SHIFT) |
		(recovery << EBU_BUSAP_WRRECOVC_SHIFT) |
		(turnaround << EBU_BUSAP_DTARDWR_SHIFT) |
		(turnaround << EBU_BUSAP_DTACS_SHIFT);
}

static volatile TUint16* FlashWords(TUint32 aBase) {
	return reinterpret_cast<volatile TUint16*>(aBase);
}

static TUint32 ReadQuery(TUint32 aBase, TUint32 aWord, TUint32 aBytes) {
	TUint32 value = 0;
	for (TUint32 i = 0; i < aBytes; ++i)
		value |= (FlashWords(aBase)[aWord + i] & 0xFF) << (i * 8);
	return value;
}

static void ResetFlash(TUint32 aBase) {
	FlashWords(aBase)[0] = EAmdReset;
	FlashWords(aBase)[0] = EIntelReadArray;
}

static void WriteAmdCommand(TUint32 aBase, TUint32 aCommand) {
	volatile TUint16* flash = FlashWords(aBase);
	flash[KAmdUnlock1Address] = EAmdUnlock1;
	flash[KAmdUnlock2Address] = EAmdUnlock2;
	flash[KAmdUnlock1Address] = aCommand;
}

// Leaves the size of the whole die in aSizeLog2. An AMD device has two ID words
static TBool IdentifyFlash(TPmb8876FlashChip& aChip, TUint32& aSizeLog2) {
	TUint32 base = aChip.iBase;
	ResetFlash(base);
	FlashWords(base)[KCfiQueryAddress] = EFlashQueryCfi;
	TBool found = ReadQuery(base, KCfiQry, 3) == KCfiSignature;
	TUint32 commandSet = ReadQuery(base, KCfiCommandSet, 2);
	aSizeLog2 = ReadQuery(base, KCfiDeviceSize, 1);
	ResetFlash(base);
	if (!found || aSizeLog2 < KMinWindowLog2)
		return false;

	if (commandSet == KCommandSetAmd) {
		WriteAmdCommand(base, EFlashReadIdentifier);
		aChip.iDevice = (FlashWords(base)[1] << 16) | FlashWords(base)[KAmdDevice2];
	} else {
		FlashWords(base)[0] = EFlashReadIdentifier;
		aChip.iDevice = FlashWords(base)[1];
	}
	aChip.iManufacturer = FlashWords(base)[0];
	ResetFlash(base);
	return true;
}

static TFlashMode FindMode(const TPmb8876FlashChip& aChip) {
	for (const TFlashType& type : KFlashTypes) {
		if (type.iManufacturer == aChip.iManufacturer && type.iDevice == aChip.iDevice)
			return type.iMode;
	}
	return EModeUnknown;
}

// Map the chips one after another from KHwFlashBase
void Pmb8876FindFlash(TPmb8876BootData& aBoot) {
	TUint32 slowBusAp = AsyncBusAp(KSlowTimings);
	TUint32 nextBase = KHwFlashBase;
	aBoot.iFlashCount = 0;
	for (TUint32 chipSelect : KFlashChipSelects) {
		SetRegion(chipSelect + KFlashWriteRegion, 0, KAsyncBusCon | EBU_BUSCON_WRITE, slowBusAp);
		if (chipSelect != 0)
			SetRegion(chipSelect, 0, KAsyncBusCon | EBU_BUSCON_WRITE, slowBusAp);
	}

	for (TUint32 chipSelect : KFlashChipSelects) {
		TPmb8876FlashChip& chip = aBoot.iFlash[aBoot.iFlashCount];
		TUint32 sizeLog2;
		chip.iChipSelect = chipSelect;
		chip.iBase = (nextBase + (1u << KMaxWindowLog2) - 1) & ~((1u << KMaxWindowLog2) - 1);
		chip.iIsBurst = false;
		SetRegion(chipSelect, EbuAddrSel(chip.iBase, KMaxWindowLog2), KAsyncBusCon, slowBusAp);
		if (!IdentifyFlash(chip, sizeLog2)) {
			SetRegion(chipSelect, 0, KAsyncBusCon | EBU_BUSCON_WRITE, slowBusAp);
			continue;
		}
		if (sizeLog2 > KMaxWindowLog2)
			sizeLog2 = KMaxWindowLog2;
		chip.iSize = 1u << sizeLog2;
		chip.iBase = (nextBase + chip.iSize - 1) & ~(chip.iSize - 1);
		SetRegion(chipSelect, EbuAddrSel(chip.iBase, sizeLog2), KAsyncBusCon, slowBusAp);
		SetRegion(chipSelect + KFlashWriteRegion, EbuAddrSel(chip.iBase, sizeLog2), KAsyncBusCon | EBU_BUSCON_WRITE,
			slowBusAp);
		nextBase = chip.iBase + chip.iSize;
		++aBoot.iFlashCount;
	}
}

static void ConfigureChip(const TPmb8876FlashChip& aChip, TFlashMode aMode, TUint32 aConfiguration) {
	volatile TUint16* flash = FlashWords(aChip.iBase);
	if (aMode == EModeWsN) {
		WriteAmdCommand(aChip.iBase, EAmdSetConfiguration);
		flash[0] = aConfiguration;
		flash[0] = EAmdReset;
	} else {
		flash[aConfiguration] = EIntelConfigurationSetup;
		flash[aConfiguration] = EIntelConfigurationConfirm;
		flash[0] = EIntelReadArray;
	}
}

static void StartBurst(const TPmb8876FlashChip& aChip, TFlashMode aMode) {
	const TBurstTimings& timings = KBurstTimings[aMode];
	TUint32 divider = NsToClocks(timings.iCycleNs, KHwEbuHz);
	TUint32 latency = NsToClocks(timings.iAccessNs, KHwEbuHz / divider) - timings.iLatencyOffset;
	TUint32 recovery = NsToClocks(timings.iRecoveryNs, KHwEbuHz);
	ConfigureChip(aChip, aMode, timings.iConfiguration | (latency << KConfigurationLatencyShift));

	EBU_BFCON = timings.iBfCon | ((divider - 1) << EBU_BFCON_EXTCLOCK_SHIFT);
	EBU_BUSAP(aChip.iChipSelect) = (NsToClocks(timings.iAddressNs, KHwEbuHz) << EBU_BUSAP_ADDRC_SHIFT) |
		(NsToClocks(timings.iCommandDelayNs, KHwEbuHz) << EBU_BUSAP_CMDDELAY_SHIFT) |
		(NsToClocks(timings.iReadWaitNs, KHwEbuHz) << EBU_BUSAP_WAITRDC_SHIFT) |
		(NsToClocks(timings.iWriteWaitNs, KHwEbuHz) << EBU_BUSAP_WAITWRC_SHIFT) |
		(divider << EBU_BUSAP_BURSTC_SHIFT) |
		(recovery << EBU_BUSAP_RDRECOVC_SHIFT) |
		(recovery << EBU_BUSAP_WRRECOVC_SHIFT) |
		(recovery << EBU_BUSAP_DTARDWR_SHIFT) |
		(recovery << EBU_BUSAP_DTACS_SHIFT);
	EBU_BUSCON(aChip.iChipSelect) = KBurstBusCon;
	(void) EBU_BUSCON(aChip.iChipSelect);
}

// Reads go through the chip select, which stays write-protected; commands go through its write region. BFCON is
// shared, so a chip that needs other burst settings than the first one stays asynchronous
void Pmb8876SetFlashTimings(TPmb8876BootData& aBoot) {
	TFlashMode burstMode = EModeUnknown;
	for (TUint32 i = 0; i < aBoot.iFlashCount; ++i) {
		TPmb8876FlashChip& chip = aBoot.iFlash[i];
		TFlashMode mode = FindMode(chip);
		TBool hasBurst = mode != EModeUnknown && mode != EModeLv18Data;
		if (hasBurst && (burstMode == EModeUnknown || burstMode == mode)) {
			burstMode = mode;
			StartBurst(chip, mode);
			chip.iIsBurst = true;
		} else {
			if (mode == EModeLv18Data)
				EBU_BUSAP(chip.iChipSelect) = AsyncBusAp(KLv18DataTimings);
			EBU_BUSCON(chip.iChipSelect) = KAsyncBusCon | EBU_BUSCON_WRITE;
		}
	}
}
