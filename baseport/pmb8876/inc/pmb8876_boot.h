#ifndef __PMB8876_BOOT_H__
#define __PMB8876_BOOT_H__

// The bootstrap maps each flash twice at the same address. Its chip select reads and stays write-protected. The EBU
// region KFlashWriteRegion above it takes the commands asynchronously and is write-enabled only for a command. The last
// region has the EMU registers
const TUint KFlashWriteRegion = 4;
const TUint KEmuRegion = 7;

// What the bootstrap found, at SSuperPageBase::iMachineData. tools/build-bootstrap.sh converts this file for the
// assembler

const TInt KMaxFlashChips = 3;
const TInt KRamBankCount = 2;

struct TPmb8876FlashChip {
	TUint32 iChipSelect;
	TUint32 iBase;
	TUint32 iSize;
	TUint32 iManufacturer;
	TUint32 iDevice;
	TUint32 iIsBurst;
};

struct TPmb8876RamBank {
	TUint32 iBase;
	TUint32 iSize;
};

struct TPmb8876BootData {
	TUint32 iNextPageTable;
	TPmb8876RamBank iRamBanks[KRamBankCount + 1];
	TUint32 iFlashCount;
	TPmb8876FlashChip iFlash[KMaxFlashChips];
};

#endif
