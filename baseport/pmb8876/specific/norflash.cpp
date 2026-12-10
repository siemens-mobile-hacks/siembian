#include "pmb8876_priv.h"
#include <kernel/cache.h>

typedef TUint16 (*TNorFlashRun)(TNorCommand* aCommand);

// NorFlashRun runs from RAM: nothing it executes may be in a flash bank that is busy
static TNorFlashRun NorRun;

void Pmb8876NorInit() {
	TInt size = NorFlashRunEnd - reinterpret_cast<const TUint8*>(&NorFlashRun);
	TAny* run = Kern::Alloc(size);
	if (run == NULL)
		Kern::Fault("NorInit", KErrNoMemory);
	memcpy(run, reinterpret_cast<const TAny*>(&NorFlashRun), size);
	Cache::IMB_Range(reinterpret_cast<TLinAddr>(run), size);
	NorRun = reinterpret_cast<TNorFlashRun>(run);
}

EXPORT_C TUint16 Pmb8876Assp::RunNorCommand(TNorCommand& aCommand) {
	return NorRun(&aCommand);
}
