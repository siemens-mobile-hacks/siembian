#include <kernel/kernel.h>
#include <kernel/kernboot.h>
#include <pmb8876.h>
#include <siemens_board.h>
#include <siemens_eeprom.h>

const TInt KHwDetMobType1 = GPIO_PIPESTAT0;
const TInt KHwDetMobType2 = GPIO_PIPESTAT1;
const TInt KHwDetMobType3 = GPIO_PIPESTAT2;
const TInt KHwDetMobType4 = GPIO_TRACEPKT0;
const TInt KHwDetBluetooth = GPIO_TRACEPKT1;
const TInt KHwDetBandSelect = GPIO_TRACEPKT3;
const TUint32 KHwDetInputConfig = GPIO_PS_MANUAL | GPIO_DIR_IN | GPIO_PDPU_NONE;
const TInt KHwidBase = 0x20;
const TInt KBandHigh = 1;
const TInt KBandLow = 2;

// EL71 v45 A01A3320 and E71 v45 A01A34DC compare GetAkku(0, 3) strictly against 0xC80.
const TInt KMinimumStartupMv = 3200;

// The PMIC switches the phone off unless its watchdog input sees an edge at least every few seconds, and no
// sooner than 450 ms after the previous one; the firmware toggles it from the frame interrupt every 2.2 s, so the
// edges keep coming while the kernel is still starting. Before reset the EL71 leaves PM_WADOG low for at least 450 ms
// (EL71 v45, 0xA04D1E5C). After a failed power-off request it toggles too fast on purpose.
const TInt KPmWadogPinGpio = GPIO_DSPOUT1;
const TInt KPmWadogFirstIntervalUs = 550000;
const TInt KPmWadogPeriodUs = 2200000;
const TInt KPmWadogMinIntervalUs = 450000;
const TInt KPmWadogTerminalPeriodUs = 112500;

const TUint8 KResetRecordType = 1;
const TUint8 KResetRecordSize = 4;
const TUint8 KDefaultBootMode = 1;
const TUint8 KNormalBootMode = 0x12;

struct TResetMailbox {
	TUint8 iType;
	TUint8 iSize;
	TUint8 iHeaderXor;
	TUint8 iLow;
	TUint8 iHigh;
	TUint8 iSubmode;
	TUint8 iDataXor;
};

__ASSERT_COMPILE(sizeof(TResetMailbox) == 7);

static const TSiemensModel KModels[] = {
	{KHwidEl71, "EL71", EVboostLightControl, EFalse, EFalse},
	{KHwidE71, "E71", EVboostSupplyEnable, ETrue, ETrue},
};

GLDEF_D SiemensBoard TheVariant;

EXPORT_C Asic* VariantInitialise() {
	return &TheVariant;
}

SiemensBoard::SiemensBoard()
	: iModel(NULL),
	iWatchdogPeriodUs(KPmWadogFirstIntervalUs),
	iWatchdogElapsedUs(0) {
}

static TBool PinIsHigh(TInt aPin) {
	return (GPIO_PIN(aPin) & GPIO_DATA) == GPIO_DATA_HIGH;
}

void SiemensBoard::ReadHardwareId() {
	const TInt KHwDetPins[] = {
		KHwDetMobType1, KHwDetMobType2, KHwDetMobType3, KHwDetMobType4, KHwDetBluetooth, KHwDetBandSelect
	};
	for (TUint i = 0; i < sizeof(KHwDetPins) / sizeof(KHwDetPins[0]); ++i)
		GPIO_PIN(KHwDetPins[i]) = KHwDetInputConfig;

	TInt id = (PinIsHigh(KHwDetMobType4) << 3) | (PinIsHigh(KHwDetMobType3) << 2) |
		(PinIsHigh(KHwDetMobType2) << 1) | PinIsHigh(KHwDetMobType1);
	iHwid = KHwidBase + id;
	iBluetooth = PinIsHigh(KHwDetBluetooth);
	iBand = PinIsHigh(KHwDetBandSelect) ? KBandHigh : KBandLow;
}

static TBool PowerKeyPressed() {
	GPIO_PIN(GPIO_KP_IN0) = GPIO_PS_MANUAL | GPIO_DIR_IN | GPIO_PDPU_PULLUP | GPIO_ENAQ_ON;
	TBool pressed = !PinIsHigh(GPIO_KP_IN0);
	GPIO_PIN(GPIO_KP_IN0) = GPIO_IS_ALT0 | GPIO_PS_ALT | GPIO_DIR_IN | GPIO_PDPU_PULLUP | GPIO_ENAQ_ON;
	return pressed;
}

void SiemensBoard::Init1() {
	iWatchdogTime = *reinterpret_cast<const TUint32*>(Kern::SuperPage().iMachineData);
	Pmb8876Assp::Init1();
	TBool key = PowerKeyPressed();
	TUint32 reset = SCU_RST_SR;
	ReadHardwareId();
	if (iHwid == KHwidEl71) {
		GPIO_PIN(GPIO_DSPIN1) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_LOW;
		GPIO_PIN(GPIO_I2S1_CLK1) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_LOW;
	}
	iStartRequested = key || (reset & (SCU_RST_SR_HDRST | SCU_RST_SR_SFTRST));
	Kern::Printf("Startup: power key %d, SCU_RST_SR %08x", key, reset);
	for (TUint i = 0; i < sizeof(KModels) / sizeof(KModels[0]); ++i) {
		if (KModels[i].iHwid == iHwid) {
			iModel = &KModels[i];
			return;
		}
	}
	Kern::Fault("SiemensHwid", iHwid);
}

void SiemensBoard::WaitForRtcOscillator(TUint32 aDelayUs) {
	TUint32 started = STM_TIM0;
	TUint32 elapsed = 0;
	while (elapsed < aDelayUs) {
		TUint32 wait = aDelayUs - elapsed;
		if (iWatchdogPeriodUs == KPmWadogFirstIntervalUs) {
			TUint32 sinceEdge = STM_TIM0 - iWatchdogTime;
			if (sinceEdge >= KPmWadogFirstIntervalUs) {
				ToggleWatchdog();
				iWatchdogTime = STM_TIM0;
			} else {
				wait = Min(wait, KPmWadogFirstIntervalUs - sinceEdge);
			}
		}
		Kern::NanoWait(wait * 1000);
		elapsed = STM_TIM0 - started;
	}
}

void SiemensBoard::Init3() {
	iWatchdogElapsedUs = STM_TIM0 - iWatchdogTime;
	Pmb8876Assp::Init3();
	SiemensEeprom::Init();
	TInt voltage = SiemensBatteryInit(iHwid);
	Kern::Printf("Startup: alarm %d, normal boot requires VBAT > %d mV", iAlarmStartup, KMinimumStartupMv);
	if (voltage < 0) {
		Kern::Printf("Startup cancelled: battery measurement failed (%d)", voltage);
		iStartRequested = EFalse;
	} else if (iAlarmStartup) {
		iStartRequested = ETrue;
	} else if (!iStartRequested) {
		Kern::Printf("Startup cancelled: no power key, restart or RTC alarm");
	} else if (voltage <= KMinimumStartupMv) {
		Kern::Printf("Startup cancelled: VBAT %d mV <= %d mV", voltage, KMinimumStartupMv);
		iStartRequested = EFalse;
	}
	Kern::Printf("Siemens %s, HWID %02X, bluetooth %d, band %d", iModel->iName, iHwid, iBluetooth, iBand);
}

TInt SiemensBoard::VariantHal(TInt aFunction, TAny* a1, TAny*) {
	switch (aFunction) {
		case EVariantHalVariantInfo: {
			TVariantInfoV01Buf infoBuf;
			TVariantInfoV01& info = infoBuf();
			info.iRomVersion = Epoc::RomHeader().iVersion;
			info.iProcessorClockInKHz = Pmb8876Assp::CpuClockInKHz();
			Kern::InfoCopy(*static_cast<TDes8*>(a1), infoBuf);
			return KErrNone;
		}
		default:
			return KErrNotSupported;
	}
}

TPtr8 SiemensBoard::MachineConfiguration() {
	return TPtr8((TUint8*)&Kern::MachineConfig(), sizeof(TMachineConfig), sizeof(TMachineConfig));
}

void SiemensBoard::RequestRestart() {
	TLinAddr address = KHwBaseSram;
	if ((SCU_CHIPID & SCU_CHIPID_CHREV) > 0x10)
		address += KHwLinSeparation;
	volatile TResetMailbox& record = *reinterpret_cast<volatile TResetMailbox*>(address);
	TUint previous = KDefaultBootMode;
	if (record.iType == KResetRecordType && record.iSize == KResetRecordSize &&
		record.iHeaderXor == (KResetRecordType ^ KResetRecordSize) &&
		record.iDataXor == (record.iLow ^ record.iHigh ^ record.iSubmode)) {
		previous = (record.iLow >> 7) | ((record.iHigh & 0x3f) << 1);
	}

	record.iLow = previous | ((KNormalBootMode & 1) << 7);
	record.iHigh = (KNormalBootMode >> 1) | (1 << 6);
	record.iSubmode = 0;
	record.iDataXor = record.iLow ^ record.iHigh;
	record.iType = KResetRecordType;
	record.iSize = KResetRecordSize;
	record.iHeaderXor = KResetRecordType ^ KResetRecordSize;
	iRestartRequested = ETrue;
}

void SiemensBoard::StartTerminalWatchdog() {
	iWatchdogPeriodUs = KPmWadogTerminalPeriodUs;
}

void SiemensBoard::ToggleWatchdog() {
	GPIO_PIN(KPmWadogPinGpio) ^= GPIO_DATA;
	iWatchdogElapsedUs = 0;
	if (iWatchdogPeriodUs == KPmWadogFirstIntervalUs)
		iWatchdogPeriodUs = KPmWadogPeriodUs;
}

// Idle may skip ticks only up to the next PM_WADOG edge, which a real tick gives
TInt SiemensBoard::MsTickIdleLimit() {
	if (iRestartRequested)
		return 0;
	return (iWatchdogPeriodUs - iWatchdogElapsedUs) / MsTickPeriod() - 1;
}

void SiemensBoard::MsTicksSkipped(TInt aTicks) {
	iWatchdogElapsedUs += aTicks * MsTickPeriod();
}

void SiemensBoard::MsTick() {
	iWatchdogElapsedUs += MsTickPeriod();
	if (iRestartRequested) {
		if (iWatchdogElapsedUs < KPmWadogMinIntervalUs)
			return;
		if (GPIO_PIN(KPmWadogPinGpio) & GPIO_DATA) {
			ToggleWatchdog();
			return;
		}
		Kern::Restart(0);
	}
	if (iWatchdogElapsedUs >= iWatchdogPeriodUs)
		ToggleWatchdog();
}
