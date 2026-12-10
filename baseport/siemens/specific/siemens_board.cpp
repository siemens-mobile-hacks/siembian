#include <kernel/kernel.h>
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

// The PMIC switches the phone off unless its watchdog input sees an edge at least every few seconds, and no
// sooner than 450 ms after the previous one; the firmware toggles it from the frame interrupt every 2.2 s, so the
// edges keep coming while the kernel is still starting. Before a reset it gives one more edge as soon as the
// minimum interval allows, and when its power-off command fails it toggles too fast on purpose.
const TInt KPmWadogPinGpio = GPIO_DSPOUT1;
const TInt KPmWadogPeriodUs = 2200000;
const TInt KPmWadogMinIntervalUs = 450000;
const TInt KPmWadogTerminalPeriodUs = 112500;

SiemensBoard::SiemensBoard(const TSiemensModel* aModels, TInt aModelCount)
	: iModel(NULL),
	iModels(aModels),
	iModelCount(aModelCount),
	iWatchdogPeriodUs(KPmWadogPeriodUs),
	iWatchdogElapsedUs(KPmWadogPeriodUs) {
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

void SiemensBoard::Init1() {
	Pmb8876Assp::Init1();
	ReadHardwareId();
	for (TInt i = 0; i < iModelCount; ++i) {
		if (iModels[i].iHwid == iHwid)
			iModel = &iModels[i];
	}
	if (iModel == NULL)
		Kern::Fault("SiemensHwid", iHwid);
}

void SiemensBoard::Init3() {
	Pmb8876Assp::Init3();
	SiemensEeprom::Init();
	SiemensBatteryInit(iHwid);
	Kern::Printf("Siemens %s, HWID %02X, bluetooth %d, band %d", iModel->iName, iHwid, iBluetooth, iBand);
}

void SiemensBoard::RequestRestart() {
	iRestartRequested = ETrue;
}

void SiemensBoard::StartTerminalWatchdog() {
	iWatchdogPeriodUs = KPmWadogTerminalPeriodUs;
}

void SiemensBoard::ToggleWatchdog() {
	GPIO_PIN(KPmWadogPinGpio) ^= GPIO_DATA;
	iWatchdogElapsedUs = 0;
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
	if (iRestartRequested && iWatchdogElapsedUs >= KPmWadogMinIntervalUs) {
		ToggleWatchdog();
		Kern::Restart(0);
	}
	if (iWatchdogElapsedUs >= iWatchdogPeriodUs)
		ToggleWatchdog();
}
