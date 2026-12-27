#include <kernel/kernel.h>
#include <platform.h>
#include <siemens_board.h>
#include <siemens_eeprom.h>

// The SG2 layout, as pmb887x-emu src/siemens/eeprom.cpp parses it: a partition has a header (the name, zero bytes at 10
// and 11, 0xFFFFFFF0 at 12) in its last 32 bytes when it has 256 KiB (E71, EL71, C81), the rest of them 0xFF, or in its
// first 16 bytes when it has 128 KiB (S75, SL75). Only blocks of the 256 KiB partitions are read. Their entry table
// grows down from the header in 32-byte entries; a block of up to 16 bytes (EELITE) or 512 bytes (EEFULL) is stored
// just below its entry, 16 bytes in every 32, a larger one linearly at the offset the entry gives.
// EELITE keeps the version of a block in its entry; EEFULL blocks start with it, followed by 5 more bytes of metadata
// when its top bit is set. A later valid entry replaces an earlier one, also across partitions in address order.
const TInt KScanWindow = 0x100000;
const TInt KScanStep = 0x10000;
const TInt KPartitionSize = 0x40000;
const TInt KSmallPartitionSize = 0x20000;
const TInt KHeaderSize = 16;
const TInt KTrailerSize = 32;
const TInt KHeaderNameSize = 8;
const TInt KHeaderFormattedOffset = 12;
const TUint8 KHeaderFormatted = 0xF0;
const TUint32 KEntryStateMask = 0xAAAAAAAA;
const TUint32 KEntryValid = 0xAAAAAA80;
const TInt KChunkSize = 0x10;
const TInt KEeLiteInlineLimit = 0x10;
const TInt KEeFullInlineLimit = 0x200;
const TInt KEeFullIdBase = 5000;
const TUint8 KEeFullVersionMetadata = 0x80;
const TInt KEeFullLongMetadataSize = 6;
const TInt KMaxPartitions = 4;
const TInt KEeFullPartitions = 2;

enum TPartitionType {
	EPartitionNone,
	EPartitionEeLite,
	EPartitionEeFull
};

struct TPartition {
	TUint32 iPhysBase;
	TInt iSize;
	const TUint8* iBase;
	TPartitionType iType;
};

// EELITE keeps 16-bit ids and sizes in the low halves of these fields, and the version in the top byte of iId
struct TEntry {
	TUint32 iState;
	TUint32 iId;
	TUint32 iSize;
	TUint32 iOffset;
	TUint32 iReserved[4];
};
__ASSERT_COMPILE(sizeof(TEntry) == 32);

struct TBlock {
	const TUint8* iData;
	TInt iSize;
	TBool iStrided;
	TInt iVersion;
};

static TPartition Partitions[KMaxPartitions];
static TInt PartitionCount;

static TInt MapFlash(TUint32 aBase, TInt aSize, DPlatChunkHw*& aChunk) {
	NKern::ThreadEnterCS();
	TInt r = DPlatChunkHw::New(aChunk, aBase, aSize, EMapAttrSupRo | EMapAttrFullyBlocking);
	NKern::ThreadLeaveCS();
	return r;
}

static void UnmapFlash(DPlatChunkHw* aChunk) {
	NKern::ThreadEnterCS();
	aChunk->Close(NULL);
	NKern::ThreadLeaveCS();
}

static TPartitionType HeaderType(const TUint8* aHeader, TInt aSize) {
	_LIT8(KEeLite, "EELITE\0\0");
	_LIT8(KEeFull, "EEFULL\0\0");
	TPtrC8 name(aHeader, KHeaderNameSize);
	TPartitionType type = name == KEeLite ? EPartitionEeLite : name == KEeFull ? EPartitionEeFull : EPartitionNone;
	if (type == EPartitionNone)
		return EPartitionNone;
	if (aHeader[10] != 0 || aHeader[11] != 0 || aHeader[KHeaderFormattedOffset] != KHeaderFormatted)
		return EPartitionNone;
	for (TInt i = KHeaderFormattedOffset + 1; i < aSize; ++i) {
		if (aHeader[i] != 0xFF)
			return EPartitionNone;
	}
	return type;
}

static void AddPartition(TUint32 aPhysBase, TInt aSize, TPartitionType aType) {
	if (PartitionCount == KMaxPartitions) {
		Kern::Printf("EEPROM: more than %d partitions, %08X skipped", KMaxPartitions, aPhysBase);
		return;
	}
	DPlatChunkHw* chunk;
	TInt r = MapFlash(aPhysBase, aSize, chunk);
	if (r != KErrNone) {
		Kern::Printf("EEPROM: partition %08X not mapped: %d", aPhysBase, r);
		return;
	}
	TPartition& partition = Partitions[PartitionCount++];
	partition.iPhysBase = aPhysBase;
	partition.iSize = aSize;
	partition.iBase = reinterpret_cast<const TUint8*>(chunk->LinearAddress());
	partition.iType = aType;
	Kern::Printf("EEPROM: %s at %08X", aType == EPartitionEeLite ? "EELITE" : "EEFULL", aPhysBase);
}

static void FindPartitions(const TPmb8876FlashChip& aChip) {
	const TInt KSteps = KScanWindow / KScanStep;
	for (TUint32 window = 0; window < aChip.iSize; window += KScanWindow) {
		DPlatChunkHw* chunk;
		if (MapFlash(aChip.iBase + window, KScanWindow, chunk) != KErrNone)
			Kern::Fault("EepromScan", aChip.iBase + window);
		const TUint8* base = reinterpret_cast<const TUint8*>(chunk->LinearAddress());
		TPartitionType starting[KSteps];
		TPartitionType ending[KSteps];
		for (TInt i = 0; i < KSteps; ++i) {
			starting[i] = HeaderType(base + i * KScanStep, KHeaderSize);
			ending[i] = HeaderType(base + (i + 1) * KScanStep - KTrailerSize, KTrailerSize);
		}
		UnmapFlash(chunk);

		for (TInt i = 0; i < KSteps; ++i) {
			TUint32 start = window + i * KScanStep;
			TUint32 end = start + KScanStep;
			if (starting[i] != EPartitionNone && aChip.iSize - start >= (TUint32) KSmallPartitionSize)
				AddPartition(aChip.iBase + start, KSmallPartitionSize, starting[i]);
			if (ending[i] != EPartitionNone && end >= (TUint32) KPartitionSize)
				AddPartition(aChip.iBase + end - KPartitionSize, KPartitionSize, ending[i]);
		}
	}
}

void SiemensEeprom::Init() {
	const TPmb8876BootData& boot = Pmb8876Assp::BootData();
	for (TUint i = 0; i < boot.iFlashCount; ++i)
		FindPartitions(boot.iFlash[i]);
}

static TUint32 ChipEnd(TUint32 aAddress) {
	const TPmb8876BootData& boot = Pmb8876Assp::BootData();
	for (TUint i = 0; i < boot.iFlashCount; ++i) {
		const TPmb8876FlashChip& chip = boot.iFlash[i];
		if (aAddress - chip.iBase < chip.iSize)
			return chip.iBase + chip.iSize;
	}
	return aAddress;
}

// The phone firmware's log EXIT is one partition next to the two of EEFULL: after them when exactly one partition fits
// between them and the end of the chip, else before them. So it is in all 22 dumps of 19 models. EXIT has no name in the
// flash, and an erased one nothing at all
EXPORT_C TInt SiemensEeprom::FindFreeFlash(const TPmb8876FlashChip& aChip, TUint32 aStart, TUint32& aEnd) {
	const TPartition* eeFull[KEeFullPartitions];
	TInt eeFullCount = 0;
	TBool eeLite = EFalse;
	TUint32 firstReserved = aChip.iBase + aChip.iSize;
	for (TInt i = 0; i < PartitionCount; ++i) {
		const TPartition& partition = Partitions[i];
		if (partition.iType == EPartitionEeLite) {
			eeLite = ETrue;
		} else {
			if (eeFullCount == KEeFullPartitions)
				return KErrCorrupt;
			eeFull[eeFullCount++] = &partition;
		}
		if (partition.iPhysBase + partition.iSize > aStart && partition.iPhysBase < firstReserved)
			firstReserved = partition.iPhysBase;
	}
	if (!eeLite || eeFullCount != KEeFullPartitions)
		return KErrNotFound;
	TInt size = eeFull[0]->iSize;
	if (eeFull[1]->iSize != size || eeFull[1]->iPhysBase != eeFull[0]->iPhysBase + size)
		return KErrCorrupt;

	TUint32 eeFullEnd = eeFull[1]->iPhysBase + size;
	TBool exitFollows = ChipEnd(eeFull[0]->iPhysBase) - eeFullEnd == (TUint32) size;
	TUint32 exit = exitFollows ? eeFullEnd : eeFull[0]->iPhysBase - size;
	if (exit + size > aStart && exit < firstReserved)
		firstReserved = exit;
	if (firstReserved <= aStart)
		return KErrCorrupt;
	aEnd = firstReserved;
	return KErrNone;
}

static const TUint8* BlockByte(const TBlock& aBlock, TInt aIndex) {
	if (!aBlock.iStrided)
		return aBlock.iData + aIndex;
	TInt chunkOffset = reinterpret_cast<TLinAddr>(aBlock.iData) & (KChunkSize - 1);
	return aBlock.iData + aIndex + ((chunkOffset + aIndex) / KChunkSize) * KChunkSize;
}

// The block an entry describes, inside its partition
static TBool DecodeEntry(const TPartition& aPartition, const TEntry* aEntry, TBlock& aBlock) {
	TBool lite = aPartition.iType == EPartitionEeLite;
	TInt size = lite ? (aEntry->iSize & 0xFFFF) : aEntry->iSize;
	if (size <= 0 || size > KPartitionSize)
		return EFalse;

	if (size <= (lite ? KEeLiteInlineLimit : KEeFullInlineLimit)) {
		TInt reserved = KChunkSize + size + (size & ~(KChunkSize - 1));
		const TUint8* entry = reinterpret_cast<const TUint8*>(aEntry);
		if (entry - aPartition.iBase < reserved)
			return EFalse;
		const TUint8* data = entry - reserved;
		if (reinterpret_cast<TLinAddr>(data) & KChunkSize)
			data += 2 * KChunkSize - (reinterpret_cast<TLinAddr>(data) & (2 * KChunkSize - 1));
		aBlock.iData = data;
		aBlock.iStrided = ETrue;
	} else {
		if (aEntry->iOffset >= (TUint32) KPartitionSize || size > KPartitionSize - (TInt) aEntry->iOffset)
			return EFalse;
		aBlock.iData = aPartition.iBase + aEntry->iOffset;
		aBlock.iStrided = EFalse;
	}
	aBlock.iSize = size;
	if (lite) {
		aBlock.iVersion = aEntry->iId >> 24;
		return ETrue;
	}

	TUint8 version = *BlockByte(aBlock, 0);
	TInt metadataSize = (version & KEeFullVersionMetadata) && version != 0xFF ? KEeFullLongMetadataSize : 1;
	if (size < metadataSize)
		return EFalse;
	aBlock.iData = BlockByte(aBlock, 1);
	aBlock.iSize = size - metadataSize;
	aBlock.iVersion = version;
	return ETrue;
}

EXPORT_C TInt SiemensEeprom::ReadBlock(TInt aId, TDes8& aData, TInt& aVersion) {
	TBlock block;
	TBool found = EFalse;
	for (TInt p = 0; p < PartitionCount; ++p) {
		const TPartition& partition = Partitions[p];
		TBool lite = partition.iType == EPartitionEeLite;
		if (lite != (aId < KEeFullIdBase) || partition.iSize != KPartitionSize)
			continue;
		TInt id = lite ? aId : aId - KEeFullIdBase;
		const TEntry* first = reinterpret_cast<const TEntry*>(partition.iBase);
		const TEntry* header = reinterpret_cast<const TEntry*>(partition.iBase + KPartitionSize - KTrailerSize);
		for (const TEntry* entry = header - 1; entry >= first; --entry) {
			if ((entry->iState & KEntryStateMask) != KEntryValid)
				continue;
			TInt entryId = lite ? (entry->iId & 0xFFFF) : entry->iId;
			if (entryId == id && DecodeEntry(partition, entry, block))
				found = ETrue;
		}
	}
	if (!found)
		return KErrNotFound;
	if (block.iSize > aData.MaxLength())
		return KErrOverflow;
	aData.SetLength(block.iSize);
	for (TInt i = 0; i < block.iSize; ++i)
		aData[i] = *BlockByte(block, i);
	aVersion = block.iVersion;
	return KErrNone;
}
