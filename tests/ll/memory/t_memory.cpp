#include <e32hal.h>
#include <e32std.h>
#include "tap.h"

// Each page is in its own megabyte, so it needs its own page table. The count is above the 40 tables of the
// internal SRAM pool, so the allocator has to continue in SDRAM.
const TInt KPages = 48;
const TInt KPageBytes = 4096;
const TInt KStride = 0x100000;
const TInt KPasses = 3;

static TInt FreeRam() {
	TMemoryInfoV1Buf info;
	TInt r = UserHal::MemoryInfo(info);
	return r == KErrNone ? info().iFreeRamInBytes : r;
}

static TUint32 Pattern(TInt aPass, TInt aPage, TInt aWord) {
	return (aPass << 24) | (aPage << 16) | aWord;
}

static TInt CommitPages(RChunk& aChunk, TInt aPass) {
	for (TInt page = 0; page < KPages; ++page) {
		TInt r = aChunk.Commit(page * KStride, KPageBytes);
		if (r != KErrNone)
			return r;
		TUint32* words = reinterpret_cast<TUint32*>(aChunk.Base() + page * KStride);
		for (TInt i = 0; i < KPageBytes / 4; ++i)
			words[i] = Pattern(aPass, page, i);
	}
	return KErrNone;
}

static TInt CountDamagedPages(const RChunk& aChunk, TInt aPass) {
	TInt damaged = 0;
	for (TInt page = 0; page < KPages; ++page) {
		const TUint32* words = reinterpret_cast<const TUint32*>(aChunk.Base() + page * KStride);
		TInt i = 0;
		while (i < KPageBytes / 4 && words[i] == Pattern(aPass, page, i))
			++i;
		if (i != KPageBytes / 4)
			++damaged;
	}
	return damaged;
}

static TInt DecommitPages(RChunk& aChunk) {
	for (TInt page = 0; page < KPages; ++page) {
		TInt r = aChunk.Decommit(page * KStride, KPageBytes);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RChunk chunk;
	TInt r = chunk.CreateDisconnectedLocal(0, 0, KPages * KStride);
	Tap::Equal(r, KErrNone, "create a sparse chunk");
	if (r != KErrNone)
		return Tap::Finish();

	TInt freeAfterFirstPass = 0;
	for (TInt pass = 1; pass <= KPasses; ++pass) {
		r = CommitPages(chunk, pass);
		Tap::Equal(r, KErrNone, "commit pages with separate page tables");
		if (r != KErrNone)
			break;
		Tap::Equal(CountDamagedPages(chunk, pass), 0, "pages keep their contents");
		Tap::Equal(DecommitPages(chunk), KErrNone, "decommit the pages");
		if (pass == 1)
			freeAfterFirstPass = FreeRam();
	}
	Tap::Equal(FreeRam(), freeAfterFirstPass, "repeated passes do not leak page tables");
	chunk.Close();
	return Tap::Finish();
}
