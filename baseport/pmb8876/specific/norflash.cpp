#include "pmb8876_priv.h"
#include <kernel/cache.h>

const TInt KNorWindow = 0x1000;
// CFI query words (JESD68): the address of the primary extended query table, and in that table the number of protection
// registers and the word address of the first one, which starts with its lock word
const TInt KCfiWords = 0x140;
const TInt KCfiPriAddress = 0x15;
const TInt KPriProtectionFields = 0xE;
const TInt KPriProtectionField1Address = 0x13;

typedef TUint16 (*TNorFlashRun)(TNorCommand* aCommand);

void Pmb8876NorInit() {
	const TUint8* code = reinterpret_cast<const TUint8*>(&NorFlashRun);
	TInt size = NorFlashRunEnd - code;
	if (size <= 0 || TUint(size) > KHwLinSeparation)
		Kern::Fault("NorCode", size);
	memcpy(reinterpret_cast<TAny*>(KHwNorPage), code, size);
	Cache::IMB_Range(KHwNorPage, size);

	const TPmb8876BootData& boot = Pmb8876Assp::BootData();
	for (TUint i = 0; i < boot.iFlashCount; ++i) {
		const TPmb8876FlashChip& chip = boot.iFlash[i];
		Kern::Printf("Flash: CS%d %04X:%X, %d MB at %08X, %s", chip.iChipSelect, chip.iManufacturer, chip.iDevice,
			chip.iSize >> 20, chip.iBase, chip.iIsBurst ? "burst" : "asynchronous");
	}
	Kern::Printf("SDRAM: %d MB", boot.iRamBanks[1].iSize >> 20);
}

EXPORT_C TUint16 Pmb8876Assp::RunNorCommand(TUint aChipSelect, TNorCommand& aCommand) {
	TUint region = aChipSelect + KFlashWriteRegion;
	aCommand.iBusCon = region == KEmuRegion ? &EBU_EMUBC : &EBU_BUSCON(region);
	TNorFlashRun run = reinterpret_cast<TNorFlashRun>(KHwNorPage);
	return run(&aCommand);
}

// Reads words of the CFI or identifier space inside the first KNorWindow bytes of a chip
static TInt ReadWords(
	TUint aChipSelect,
	TPhysAddr aBase,
	TUint32 aWord,
	TNorFlashCommand aMode,
	TUint16* aData,
	TInt aWords
) {
	DPlatChunkHw* chunk;
	NKern::ThreadEnterCS();
	TInt r = DPlatChunkHw::New(chunk, aBase, KNorWindow, EMapAttrSupRw | EMapAttrFullyBlocking);
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		return r;

	TNorCommand command;
	command.iAddress = reinterpret_cast<volatile TUint16*>(chunk->LinearAddress()) + aWord;
	command.iData = aData;
	command.iWords = aWords;
	command.iSetup = aMode;
	command.iConfirm = 0;
	Pmb8876Assp::RunNorCommand(aChipSelect, command);

	NKern::ThreadEnterCS();
	chunk->Close(NULL);
	NKern::ThreadLeaveCS();
	return KErrNone;
}

EXPORT_C TInt Pmb8876Assp::ReadNorCfi(TUint aChipSelect, TPhysAddr aBase, TUint16* aData, TInt aWords) {
	return ReadWords(aChipSelect, aBase, 0, ENorQueryCfi, aData, aWords);
}

// The word address of protection register 1, or 0 when the flash reports none
static TUint32 ProtectionRegister1(const TUint16 aCfi[KCfiWords]) {
	TInt pri = (aCfi[KCfiPriAddress] & 0xFF) | ((aCfi[KCfiPriAddress + 1] & 0xFF) << 8);
	if (pri == 0 || pri + KPriProtectionField1Address + 4 > KCfiWords || (aCfi[pri + KPriProtectionFields] & 0xFF) < 2)
		return 0;
	TUint32 address = 0;
	for (TInt i = 3; i >= 0; --i)
		address = (address << 8) | (aCfi[pri + KPriProtectionField1Address + i] & 0xFF);
	return address;
}

// The one-time programmable words of protection register 1 after its lock word
EXPORT_C TInt Pmb8876Assp::ReadNorUserOtp(TUint aChipSelect, TPhysAddr aBase, TUint16* aData, TInt aWords) {
	TUint16 cfi[KCfiWords];
	TInt r = ReadNorCfi(aChipSelect, aBase, cfi, KCfiWords);
	if (r != KErrNone)
		return r;
	TUint32 lockWord = ProtectionRegister1(cfi);
	if (lockWord == 0 || lockWord >= KNorWindow / sizeof(TUint16) - aWords)
		return KErrNotFound;
	return ReadWords(aChipSelect, aBase, lockWord + 1, ENorReadIdentifier, aData, aWords);
}
