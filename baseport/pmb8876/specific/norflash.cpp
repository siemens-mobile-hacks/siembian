#include "pmb8876_priv.h"
#include "norflash.h"
#include <kernel/cache.h>
#include <pmb8876_nor.h>

_LIT(KNorLockName, "NorFlash");
_LIT(KNorCommandLockName, "NorFlashCommand");
const TInt KUsPerMs = 1000;
const TUint32 KErasedWord = 0xFFFFFFFF;

static TNorChip Chips[KMaxFlashChips];
static TInt ChipCount;

void NorRomLock(DMutex* aLock) {
	Kern::MutexWait(*aLock);
}

void NorRomUnlock(DMutex* aLock) {
	Kern::MutexSignal(*aLock);
}

static TBool HasReaders(const nor_die_t& aDie) {
	for (TInt i = 0; i < NOR_MAX_PARTITIONS; ++i) {
		if (aDie.partition_readers[i] != 0)
			return ETrue;
	}
	return EFalse;
}

static TBool IsWaitingForChip() {
	for (TInt i = 0; i < ChipCount; ++i) {
		if (Chips[i].iCommandThread == NKern::CurrentThread())
			return !HasReaders(Chips[i].iDie);
	}
	return EFalse;
}

// A program takes less than a tick, so the thread that sent the command polls the chip. A thread that waits for another
// one must let it run, also when its own priority is higher
void NorRomSleep(TUint32 aUs) {
	if (aUs < TUint32(KMsTickPeriod) && IsWaitingForChip())
		return;
	NKern::Sleep(Max(NKern::TimerTicks(aUs / KUsPerMs), 1));
}

static TInt NorError(nor_status_t aStatus) {
	switch (aStatus) {
		case NOR_STATUS_DONE:
			return KErrNone;
		case NOR_STATUS_LOCKED:
			return KErrAccessDenied;
		case NOR_STATUS_INVALID:
			return KErrArgument;
		case NOR_STATUS_UNSUPPORTED:
			return KErrNotSupported;
		default:
			return KErrGeneral;
	}
}

static TInt OpenChip(const TPmb8876FlashChip& aFlash, TNorChip& aChip) {
	DPlatChunkHw* chunk;
	TInt r = DPlatChunkHw::New(chunk, aFlash.iBase, aFlash.iSize, EMapAttrSupRw | EMapAttrFullyBlocking);
	if (r != KErrNone)
		return r;
	TUint region = aFlash.iChipSelect + KFlashWriteRegion;
	aChip.iBusCon = region == KEmuRegion ? &EBU_EMUBC : &EBU_BUSCON(region);

	TInt irq = NKern::DisableAllInterrupts();
	*aChip.iBusCon &= ~EBU_BUSCON_WRITE;
	TBool found = nor_probe(&aChip.iDie, reinterpret_cast<volatile TAny*>(chunk->LinearAddress()));
	*aChip.iBusCon |= EBU_BUSCON_WRITE;
	NKern::RestoreInterrupts(irq);
	if (!found || aChip.iDie.size != aFlash.iSize) {
		chunk->Close(NULL);
		return KErrNotSupported;
	}

	const TRomHeader& rom = Epoc::RomHeader();
	aChip.iRomStart = Epoc::LinearToPhysical(rom.iRomBase);
	aChip.iRomEnd = aChip.iRomStart + rom.iRomSize;
	aChip.iBase = aFlash.iBase;
	aChip.iDie.context = &aChip;
	r = Kern::MutexCreate(aChip.iLock, KNorLockName, KMutexOrdGeneral0);
	if (r != KErrNone)
		return r;
	return Kern::MutexCreate(aChip.iCommandLock, KNorCommandLockName, KMutexOrdGeneral1);
}

void Pmb8876Nor::Init() {
	Cache::IMB_Range(reinterpret_cast<TLinAddr>(NorRamStart), NorRamEnd - NorRamStart);

	const TPmb8876BootData& boot = Pmb8876Assp::BootData();
	for (TUint i = 0; i < boot.iFlashCount; ++i) {
		const TPmb8876FlashChip& flash = boot.iFlash[i];
		TInt r = OpenChip(flash, Chips[ChipCount]);
		Kern::Printf("Flash: CS%d %04X:%X, %d MB at %08X, %s, %d", flash.iChipSelect, flash.iManufacturer,
			flash.iDevice, flash.iSize >> 20, flash.iBase, flash.iIsBurst ? "burst" : "asynchronous", r);
		if (r == KErrNone)
			++ChipCount;
	}
	Kern::Printf("SDRAM: %d MB", boot.iRamBanks[1].iSize >> 20);
}

static TNorChip* FindChip(TPhysAddr aAddress) {
	for (TInt i = 0; i < ChipCount; ++i) {
		if (aAddress - Chips[i].iBase < Chips[i].iDie.size)
			return &Chips[i];
	}
	return NULL;
}

EXPORT_C TInt Pmb8876Nor::ReadStart(TPhysAddr aAddress, TInt aSize, const TUint8*& aData) {
	TNorChip* chip = FindChip(aAddress);
	if (chip == NULL)
		return KErrNotFound;
	TUint32 offset = aAddress - chip->iBase;
	aData = const_cast<const TUint8*>(chip->iDie.base) + offset;
	NKern::ThreadEnterCS();
	TInt r = NorError(nor_sync_read_start(&chip->iDie, offset, aSize));
	if (r != KErrNone)
		NKern::ThreadLeaveCS();
	return r;
}

EXPORT_C void Pmb8876Nor::ReadStop(TPhysAddr aAddress, TInt aSize) {
	TNorChip* chip = FindChip(aAddress);
	nor_sync_read_stop(&chip->iDie, aAddress - chip->iBase, aSize);
	NKern::ThreadLeaveCS();
}

// Programs, erases and OTP reads take turns, so a read of the OTP waits for one erase and not for a whole format
static void CommandStart(TNorChip& aChip) {
	NKern::ThreadEnterCS();
	Kern::MutexWait(*aChip.iCommandLock);
	aChip.iCommandThread = NKern::CurrentThread();
}

static void CommandStop(TNorChip& aChip) {
	aChip.iCommandThread = NULL;
	Kern::MutexSignal(*aChip.iCommandLock);
	NKern::ThreadLeaveCS();
}

// Many chips lock all blocks at power-up
EXPORT_C TInt Pmb8876Nor::Program(TPhysAddr aAddress, const TUint8* aData, TInt aSize) {
	TNorChip* chip = FindChip(aAddress);
	if (chip == NULL)
		return KErrNotFound;
	TUint32 offset = aAddress - chip->iBase;
	CommandStart(*chip);
	nor_status_t status = nor_sync_set_lock(&chip->iDie, offset, aSize, false);
	if (status == NOR_STATUS_DONE)
		status = nor_sync_program(&chip->iDie, offset, aData, aSize).status;
	CommandStop(*chip);
	return NorError(status);
}

// A block whose erase was cut short can read as erased, so the chip has to confirm it. The check masks the interrupts
// for about 3 ms, so it is only made for a block that reads as erased
static TBool IsErased(TNorChip& aChip, const nor_block_t& aBlock) {
	if (!aChip.iDie.can_check_blank)
		return EFalse;
	if (nor_sync_read_start(&aChip.iDie, aBlock.offset, aBlock.size) != NOR_STATUS_DONE)
		return EFalse;
	const volatile TUint32* word = reinterpret_cast<const volatile TUint32*>(aChip.iDie.base + aBlock.offset);
	const volatile TUint32* end = word + aBlock.size / sizeof(TUint32);
	while (word < end && *word == KErasedWord)
		++word;
	nor_sync_read_stop(&aChip.iDie, aBlock.offset, aBlock.size);
	return word == end && nor_sync_blank_check(&aChip.iDie, &aBlock).status == NOR_STATUS_DONE;
}

EXPORT_C TInt Pmb8876Nor::Erase(TPhysAddr aAddress, TInt aSize) {
	TNorChip* chip = FindChip(aAddress);
	if (chip == NULL)
		return KErrNotFound;
	TUint32 offset = aAddress - chip->iBase;
	TUint32 end = offset + aSize;
	CommandStart(*chip);
	nor_status_t status = nor_sync_set_lock(&chip->iDie, offset, aSize, false);
	while (status == NOR_STATUS_DONE && offset < end) {
		nor_block_t block;
		if (nor_get_block(&chip->iDie, offset, &block) && block.offset == offset && block.size <= end - offset) {
			if (!IsErased(*chip, block))
				status = nor_sync_erase(&chip->iDie, &block).status;
			offset += block.size;
		} else {
			status = NOR_STATUS_INVALID;
		}
	}
	CommandStop(*chip);
	return NorError(status);
}

EXPORT_C TInt Pmb8876Nor::LargestBlock(TPhysAddr aAddress, TInt& aSize) {
	TNorChip* chip = FindChip(aAddress);
	if (chip == NULL)
		return KErrNotFound;
	aSize = 0;
	for (TUint i = 0; i < chip->iDie.region_count; ++i)
		aSize = Max(aSize, TInt(chip->iDie.regions[i].block_size));
	return KErrNone;
}

EXPORT_C TInt Pmb8876Nor::ReadOtp(TPhysAddr aChip, TInt aOffset, TUint8* aData, TInt aSize) {
	TNorChip* chip = FindChip(aChip);
	if (chip == NULL)
		return KErrNotFound;
	CommandStart(*chip);
	nor_status_t status = nor_sync_otp_read(&chip->iDie, aOffset, aData, aSize);
	CommandStop(*chip);
	return NorError(status);
}
