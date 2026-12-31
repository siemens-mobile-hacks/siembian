#include <kernel/kernel.h>
#include <pd161971a.h>

enum TPd161971aCommand {
	EPdSleepIn = 0x10,
	EPdSleepOut = 0x11,
	EPdDisplayOff = 0x28,
	EPdDisplayOn = 0x29,
	EPdColumnAddressSet = 0x2A,
	EPdRowAddressSet = 0x2B,
	EPdMemoryWrite = 0x2C,
	EPdColourSet = 0x2D,
	EPdMemoryAccessControl = 0x36,
	EPdPixelFormat = 0x3A
};

const TUint8 KPdPixelFormatRgb565 = 0x05;
const TUint8 KPdScanTopLeftFirst = 0x00;

const TInt KPdResetPulses = 2;
const TInt KPdResetPhaseMs = 46;
const TInt KPdSettleMs = 9;
const TInt KPdDisplayOffMs = 692;

// No source at hand gives the physical size of the panel: this assumes a 2.2 inch 3:4 panel
static const TDisplayGeometry KPdGeometry = {240, 320, 1901, 2534, 0};

static const TDisplayBusTiming KPdBusTiming = {0, 4, 1, 0, 4, 1, 3};

static void WriteParameter(MDisplayBus& aBus, TUint8 aCommand, TUint8 aValue) {
	aBus.WriteCommand(aCommand);
	aBus.WriteData(aValue);
}

static void WriteRange(MDisplayBus& aBus, TUint8 aCommand, TInt aFirst, TInt aLast) {
	aBus.WriteCommand(aCommand);
	aBus.WriteData(aFirst >> 8);
	aBus.WriteData(aFirst & 0xFF);
	aBus.WriteData(aLast >> 8);
	aBus.WriteData(aLast & 0xFF);
}

static void WriteFiveBitLevels(MDisplayBus& aBus) {
	for (TInt level = 0; level < 31; ++level)
		aBus.WriteData(level * 2);
	aBus.WriteData(63);
}

// The panel looks up the 6-bit level of each RGB565 component in this table
static void WriteColourTable(MDisplayBus& aBus) {
	aBus.WriteCommand(EPdColourSet);
	WriteFiveBitLevels(aBus);
	for (TInt level = 0; level < 64; ++level)
		aBus.WriteData(level);
	WriteFiveBitLevels(aBus);
}

static void WriteSetup(MDisplayBus& aBus) {
	aBus.WriteCommand(EPdSleepOut);
	NKern::Sleep(NKern::TimerTicks(KPdSettleMs));
	WriteColourTable(aBus);
	WriteParameter(aBus, EPdPixelFormat, KPdPixelFormatRgb565);
	NKern::Sleep(NKern::TimerTicks(KPdSettleMs));
}

const TDisplayGeometry& TPd161971a::Geometry() const {
	return KPdGeometry;
}

const TDisplayBusTiming& TPd161971a::BusTiming() const {
	return KPdBusTiming;
}

void TPd161971a::Initialise(MDisplayBus& aBus) {
	for (TInt i = 0; i < KPdResetPulses; ++i) {
		aBus.SetReset(ETrue);
		NKern::Sleep(NKern::TimerTicks(KPdResetPhaseMs));
		aBus.SetReset(EFalse);
		NKern::Sleep(NKern::TimerTicks(KPdResetPhaseMs));
	}
	WriteSetup(aBus);
}

void TPd161971a::SwitchOn(MDisplayBus& aBus) {
	WriteSetup(aBus);
	aBus.WriteCommand(EPdDisplayOn);
}

void TPd161971a::SwitchOff(MDisplayBus& aBus) {
	aBus.WriteCommand(EPdDisplayOff);
	NKern::Sleep(NKern::TimerTicks(KPdDisplayOffMs));
	aBus.WriteCommand(EPdSleepIn);
	aBus.SetReset(ETrue);
}

void TPd161971a::StartFrame(MDisplayBus& aBus, TInt aLeft, TInt aFirstRow, TInt aRight, TInt aEndRow) {
	WriteParameter(aBus, EPdMemoryAccessControl, KPdScanTopLeftFirst);
	WriteRange(aBus, EPdColumnAddressSet, aLeft, aRight - 1);
	WriteRange(aBus, EPdRowAddressSet, aFirstRow, aEndRow - 1);
	aBus.WriteCommand(EPdMemoryWrite);
}
