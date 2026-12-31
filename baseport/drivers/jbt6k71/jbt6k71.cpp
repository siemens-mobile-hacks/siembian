#include <kernel/kernel.h>
#include <jbt6k71.h>

enum TJbtRegister {
	EJbtOscillation = 0x000,
	EJbtDriverOutputControl = 0x001,
	EJbtLcdDrivingSignal = 0x002,
	EJbtEntryMode = 0x003,
	EJbtDisplayMode1 = 0x007,
	EJbtFrFrequencyAdjustment = 0x00D,
	EJbtLtpsControl1 = 0x012,
	EJbtLtpsControl2 = 0x013,
	EJbtAmplifierCapability = 0x01C,
	EJbtMode = 0x01D,
	EJbtPowerOffLineCount = 0x01E,
	EJbtDisplayControl = 0x100,
	EJbtAutoManagementControl = 0x101,
	EJbtPowerSupplyControl1 = 0x102,
	EJbtPowerSupplyControl2 = 0x103,
	EJbtPowerSupplyControl4 = 0x105,
	EJbtRamAddressLow = 0x200,
	EJbtRamAddressHigh = 0x201,
	EJbtGramData = 0x202,
	EJbtGrayScale1 = 0x300,
	EJbtGrayScale2 = 0x301,
	EJbtGrayScale3 = 0x302,
	EJbtGrayScale4 = 0x303,
	EJbtGrayScale5 = 0x304,
	EJbtBlueOffset = 0x305,
	EJbtScreen1DriveStart = 0x402,
	EJbtScreen1DriveEnd = 0x403,
	EJbtHorizontalRamStart = 0x406,
	EJbtHorizontalRamEnd = 0x407,
	EJbtVerticalRamStart = 0x408,
	EJbtVerticalRamEnd = 0x409
};

struct TJbtRegisterValue {
	TUint16 iIndex;
	TUint16 iValue;
};

static const TJbtRegisterValue KJbtInitialState[] = {
	{EJbtOscillation, 0x0001},
	{EJbtDriverOutputControl, 0x0027},
	{EJbtLcdDrivingSignal, 0x0200},
	{EJbtEntryMode, 0x0120},
	{EJbtDisplayMode1, 0x4004},
	{EJbtFrFrequencyAdjustment, 0x0011},
	{EJbtLtpsControl1, 0x0303},
	{EJbtLtpsControl2, 0x0102},
	{EJbtAmplifierCapability, 0x0000},
	{EJbtPowerSupplyControl1, 0x00F6},
	{EJbtPowerSupplyControl2, 0x0007},
	{EJbtPowerSupplyControl4, 0x0111},
	{EJbtGrayScale1, 0x0200},
	{EJbtGrayScale2, 0x0002},
	{EJbtGrayScale3, 0x0000},
	{EJbtGrayScale4, 0x0300},
	{EJbtGrayScale5, 0x0700},
	{EJbtBlueOffset, 0x0070},
	{EJbtScreen1DriveStart, 0x0000},
	{EJbtScreen1DriveEnd, 0x013F},
	{EJbtHorizontalRamStart, 0x0000},
	{EJbtHorizontalRamEnd, 0x00EF},
	{EJbtVerticalRamStart, 0x0000},
	{EJbtVerticalRamEnd, 0x013F},
	{EJbtRamAddressLow, 0x00EF},
	{EJbtRamAddressHigh, 0x0000}
};

const TUint KJbtInitialStateCount = sizeof(KJbtInitialState) / sizeof(KJbtInitialState[0]);
const TUint KJbtGammaStateCount = 18;

// With ENTRY_MODE 0x0120 the address counter starts each frame at the right end of the first line
const TUint16 KJbtFrameStartX = 0x00EF;
const TUint16 KJbtFrameStartY = 0x0000;

const TUint16 KJbtDisplayIdle = 0xC010;
const TUint16 KJbtDisplayOn = 0xF7FE;
const TUint16 KJbtDisplayOff = 0x0010;

// The reset value of display mode 2 gives 8 rows to each porch
const TInt KJbtBlankRows = 8 + 8;

// No source at hand gives the physical size of the panel: this assumes a 2.2 inch 3:4 panel
static const TDisplayGeometry KJbtGeometry = {240, 320, 1901, 2534, KJbtBlankRows};

static const TDisplayBusTiming KJbtBusTiming = {0, 4, 0, 0, 4, 0, 2};

static void WriteCommand(MDisplayBus& aBus, TUint16 aCommand) {
	aBus.WriteCommand(aCommand >> 8);
	aBus.WriteCommand(aCommand & 0xFF);
}

static void WriteRegister(MDisplayBus& aBus, TUint16 aIndex, TUint16 aValue) {
	WriteCommand(aBus, aIndex);
	aBus.WriteData(aValue >> 8);
	aBus.WriteData(aValue & 0xFF);
}

static void WriteRegisters(MDisplayBus& aBus, const TJbtRegisterValue* aValues, TUint aCount) {
	for (TUint i = 0; i < aCount; ++i)
		WriteRegister(aBus, aValues[i].iIndex, aValues[i].iValue);
}

// Four zero data bytes with CD low and RD high, both driven by hand, synchronise the 8-bit interface
static void WriteSetup(MDisplayBus& aBus, TUint aRegisterCount) {
	WriteRegister(aBus, 0x05FF, 0x0000);
	aBus.HoldControlLines(EFalse, ETrue);
	for (TInt i = 0; i < 4; ++i)
		aBus.WriteData(0);
	aBus.HoldControlLines(ETrue, EFalse);
	aBus.ReleaseControlLines();
	WriteRegister(aBus, EJbtMode, 0x0005);
	NKern::Sleep(NKern::TimerTicks(1));
	WriteRegisters(aBus, KJbtInitialState, aRegisterCount);
}

const TDisplayGeometry& TJbt6k71::Geometry() const {
	return KJbtGeometry;
}

const TDisplayBusTiming& TJbt6k71::BusTiming() const {
	return KJbtBusTiming;
}

void TJbt6k71::Initialise(MDisplayBus& aBus) {
	aBus.SetReset(ETrue);
	NKern::Sleep(NKern::TimerTicks(10));
	aBus.SetReset(EFalse);
	NKern::Sleep(NKern::TimerTicks(120));
	for (TInt i = 0; i < 3; ++i) {
		WriteCommand(aBus, EJbtOscillation);
		NKern::Sleep(NKern::TimerTicks(1));
	}
	WriteSetup(aBus, KJbtInitialStateCount);
	WriteRegister(aBus, EJbtDisplayControl, KJbtDisplayIdle);
	NKern::Sleep(NKern::TimerTicks(30));
	WriteRegister(aBus, EJbtAutoManagementControl, 0x0001);
}

void TJbt6k71::SwitchOn(MDisplayBus& aBus) {
	WriteSetup(aBus, KJbtGammaStateCount);
	WriteRegister(aBus, EJbtDisplayControl, KJbtDisplayOn);
}

void TJbt6k71::SwitchOff(MDisplayBus& aBus) {
	static const TJbtRegisterValue KJbtRestoreState[] = {
		{EJbtPowerSupplyControl1, 0x00F6},
		{EJbtFrFrequencyAdjustment, 0x0011},
		{EJbtLcdDrivingSignal, 0x0200},
		{EJbtEntryMode, 0x0120},
		{EJbtDisplayMode1, 0x4004},
		{EJbtAmplifierCapability, 0x0000},
	};
	static const TJbtRegisterValue KJbtFullWindow[] = {
		{EJbtScreen1DriveStart, 0x0000},
		{EJbtScreen1DriveEnd, 0x013F},
		{EJbtHorizontalRamStart, 0x0000},
		{EJbtHorizontalRamEnd, 0x00EF},
		{EJbtVerticalRamStart, 0x0000},
		{EJbtVerticalRamEnd, 0x013F},
		{EJbtRamAddressLow, KJbtFrameStartX},
		{EJbtRamAddressHigh, KJbtFrameStartY},
	};
	static const TUint16 KJbtPowerOffSteps[] = {0xF7EE, 0xF012, 0xE011, 0xC011};

	WriteRegisters(aBus, KJbtRestoreState, sizeof(KJbtRestoreState) / sizeof(KJbtRestoreState[0]));
	NKern::Sleep(NKern::TimerTicks(1));
	WriteRegisters(aBus, KJbtFullWindow, sizeof(KJbtFullWindow) / sizeof(KJbtFullWindow[0]));
	WriteRegister(aBus, EJbtPowerOffLineCount, 0x000A);
	for (TUint i = 0; i < sizeof(KJbtPowerOffSteps) / sizeof(KJbtPowerOffSteps[0]); ++i) {
		WriteRegister(aBus, EJbtDisplayControl, KJbtPowerOffSteps[i]);
		NKern::Sleep(NKern::TimerTicks(50));
	}
	WriteRegister(aBus, EJbtDisplayControl, 0x4010);
	NKern::Sleep(NKern::TimerTicks(25));
	WriteRegister(aBus, EJbtDisplayControl, KJbtDisplayOff);
	NKern::Sleep(NKern::TimerTicks(5));
	aBus.SetReset(ETrue);
}

void TJbt6k71::StartFrame(MDisplayBus& aBus, TInt aLeft, TInt aFirstRow, TInt aRight, TInt aEndRow) {
	TInt startX = KJbtFrameStartX - aLeft;
	WriteRegister(aBus, EJbtHorizontalRamStart, KJbtFrameStartX + 1 - aRight);
	WriteRegister(aBus, EJbtHorizontalRamEnd, startX);
	WriteRegister(aBus, EJbtVerticalRamStart, aFirstRow);
	WriteRegister(aBus, EJbtVerticalRamEnd, aEndRow - 1);
	WriteRegister(aBus, EJbtRamAddressLow, startX);
	WriteRegister(aBus, EJbtRamAddressHigh, aFirstRow);
	WriteCommand(aBus, EJbtGramData);
}
