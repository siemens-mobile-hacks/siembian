#include <e32debug.h>
#include <e32power.h>
#include <e32svr.h>
#include <u32hal.h>
#include "../inc/ramcheck.h"
#include <f32file.h>

const TInt KTableCount = KSramTables + 8;
const TInt KPageBytes = 4096;

static TInt CheckMappings(RChunk& aChunk, TInt aPass, TUint64& aSlots) {
	TInt external = 0;
	for (TInt i = 0; i < KTableCount; ++i) {
		TInt offset = i * KRamCheckStride;
		TInt result = aChunk.Commit(offset, KPageBytes);
		if (result != KErrNone)
			return result;
		TUint8* page = aChunk.Base() + offset;
		*page = i + aPass;
		TInt slot = UserSvr::HalFunction(EHalGroupVariant, KRamCheckTable, page, NULL);
		if (slot < 0)
			return slot;
		if (slot == KSramTables) {
			++external;
			continue;
		}
		TUint64 bit = TUint64(1) << slot;
		if (aSlots & bit)
			return KErrCorrupt;
		aSlots |= bit;
	}
	RDebug::Print(_L("L2 pass %d SRAM mask %08x%08x SDRAM %d"), aPass, I64HIGH(aSlots), I64LOW(aSlots), external);
	// An old kernel only allocates the leftover slots of the last boot page.
	if (!external || KTableCount - external < 4)
		return KErrCorrupt;
	for (TInt i = 0; i < KTableCount; ++i) {
		TInt offset = i * KRamCheckStride;
		if (aChunk.Base()[offset] != i + aPass)
			return KErrCorrupt;
		TInt result = aChunk.Decommit(offset, KPageBytes);
		if (result != KErrNone)
			return result;
	}
	return KErrNone;
}

static TInt CheckPageTables() {
	RChunk chunk;
	TInt result = chunk.CreateDisconnectedLocal(0, 0, KRamCheckStride * KTableCount);
	if (result != KErrNone)
		return result;
	TUint64 first = 0;
	TUint64 second = 0;
	result = CheckMappings(chunk, 1, first);
	if (result == KErrNone)
		result = CheckMappings(chunk, 2, second);
	chunk.Close();
	if (result == KErrNone && first != second)
		return KErrCorrupt;
	return result;
}

GLDEF_C TInt E32Main() {
	RFs fs;
	TInt result = fs.Connect();
	if (result == KErrNone) {
		TVolumeInfo volume;
		result = fs.Volume(volume, EDriveC);
		if (result == KErrNone && volume.iDrive.iType != EMediaRam)
			result = KErrCorrupt;
		fs.Close();
	}
	RDebug::Print(_L("TextShell RAM drive check %d"), result);
	if (result == KErrNone) {
		result = CheckPageTables();
		RDebug::Print(_L("TextShell L2 reuse check %d"), result);
	}
	TInt power = Power::EnableWakeupEvents(EPwOff);
	if (power == KErrNone)
		power = Power::PowerDown();
	RDebug::Print(_L("RAM power off returned %d"), power);
	return result == KErrNone ? power : result;
}
