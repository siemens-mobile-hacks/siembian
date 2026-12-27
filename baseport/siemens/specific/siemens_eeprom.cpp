#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876_map.h>
#include <siemens_board.h>
#include <siemens_eeprom.h>

// The SG2 layout, as pmb887x-emu src/siemens/eeprom.cpp parses it: each partition of 256 KiB ends with a 32-byte
// header (the name, zero bytes at 10 and 11, 0xF0 at 12, 0xFF to the end) in the last 32 bytes of a 64 KiB step.
// Its entry table grows down from the header in 32-byte entries; a block of up to 16 bytes (EELITE) or 512 bytes
// (EEFULL) is stored just below its entry, 16 bytes in every 32, a larger one linearly at the offset the entry gives.
// EELITE keeps the version of a block in its entry; EEFULL blocks start with it, followed by 5 more bytes of metadata
// when its top bit is set. A later valid entry replaces an earlier one, also across partitions in address order.
const TInt KScanWindow = 0x100000;
const TInt KScanStep = 0x10000;
const TInt KPartitionSize = 0x40000;
const TInt KHeaderSize = 32;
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

enum TPartitionType {
	EPartitionNone,
	EPartitionEeLite,
	EPartitionEeFull
};

struct TPartition {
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

static TInt MapFlash(TUint32 aOffset, TInt aSize, DPlatChunkHw*& aChunk) {
	NKern::ThreadEnterCS();
	TInt r = DPlatChunkHw::New(aChunk, KHwFlashBase + aOffset, aSize, EMapAttrSupRo | EMapAttrFullyBlocking);
	NKern::ThreadLeaveCS();
	return r;
}

static void UnmapFlash(DPlatChunkHw* aChunk) {
	NKern::ThreadEnterCS();
	aChunk->Close(NULL);
	NKern::ThreadLeaveCS();
}

static TPartitionType HeaderType(const TUint8* aHeader) {
	_LIT8(KEeLite, "EELITE\0\0");
	_LIT8(KEeFull, "EEFULL\0\0");
	TPtrC8 name(aHeader, KHeaderNameSize);
	TPartitionType type = name == KEeLite ? EPartitionEeLite : name == KEeFull ? EPartitionEeFull : EPartitionNone;
	if (type == EPartitionNone)
		return EPartitionNone;
	if (aHeader[10] != 0 || aHeader[11] != 0 || aHeader[KHeaderFormattedOffset] != KHeaderFormatted)
		return EPartitionNone;
	for (TInt i = KHeaderFormattedOffset + 1; i < KHeaderSize; ++i) {
		if (aHeader[i] != 0xFF)
			return EPartitionNone;
	}
	return type;
}

static void AddPartition(TUint32 aOffset, TPartitionType aType) {
	if (PartitionCount == KMaxPartitions) {
		Kern::Printf("EEPROM: more than %d partitions, %08X skipped", KMaxPartitions, KHwFlashBase + aOffset);
		return;
	}
	DPlatChunkHw* chunk;
	TInt r = MapFlash(aOffset, KPartitionSize, chunk);
	if (r != KErrNone) {
		Kern::Printf("EEPROM: partition %08X not mapped: %d", KHwFlashBase + aOffset, r);
		return;
	}
	Partitions[PartitionCount].iBase = reinterpret_cast<const TUint8*>(chunk->LinearAddress());
	Partitions[PartitionCount].iType = aType;
	++PartitionCount;
	Kern::Printf("EEPROM: %s at %08X", aType == EPartitionEeLite ? "EELITE" : "EEFULL", KHwFlashBase + aOffset);
}

void SiemensEeprom::Init() {
	TUint32 flashSize = Pmb8876Assp::NorFlashSize(KNorChipSelect);
	for (TUint32 window = 0; window < flashSize; window += KScanWindow) {
		DPlatChunkHw* chunk;
		if (MapFlash(window, KScanWindow, chunk) != KErrNone)
			Kern::Fault("EepromScan", window);
		const TUint8* base = reinterpret_cast<const TUint8*>(chunk->LinearAddress());
		TPartitionType found[KScanWindow / KScanStep];
		for (TInt step = 0; step < KScanWindow; step += KScanStep)
			found[step / KScanStep] = HeaderType(base + step + KScanStep - KHeaderSize);
		UnmapFlash(chunk);

		for (TInt step = 0; step < KScanWindow; step += KScanStep) {
			TUint32 end = window + step + KScanStep;
			if (found[step / KScanStep] != EPartitionNone && end >= KPartitionSize)
				AddPartition(end - KPartitionSize, found[step / KScanStep]);
		}
	}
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
		if (lite != (aId < KEeFullIdBase))
			continue;
		TInt id = lite ? aId : aId - KEeFullIdBase;
		const TEntry* first = reinterpret_cast<const TEntry*>(partition.iBase);
		const TEntry* header = reinterpret_cast<const TEntry*>(partition.iBase + KPartitionSize - KHeaderSize);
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
