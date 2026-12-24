#include "pmb8876_priv.h"
#include <kernel/cache.h>

typedef TUint16 (*TNorFlashRun)(TNorCommand* aCommand);

void Pmb8876NorInit() {
	const TUint8* code = reinterpret_cast<const TUint8*>(&NorFlashRun);
	TInt size = NorFlashRunEnd - code;
	if (size <= 0 || TUint(size) > KHwLinSeparation)
		Kern::Fault("NorCode", size);
	memcpy(reinterpret_cast<TAny*>(KHwNorPage), code, size);
	Cache::IMB_Range(KHwNorPage, size);
}

// The size of the EBU CS0 window over the NOR flash, as the bootstrap set it to the flash
EXPORT_C TUint32 Pmb8876Assp::NorFlashSize() {
	TUint32 mask = (EBU_ADDRSEL(0) & EBU_ADDRSEL_MASK) >> EBU_ADDRSEL_MASK_SHIFT;
	return 1u << (27 - mask);
}

EXPORT_C TUint16 Pmb8876Assp::RunNorCommand(TNorCommand& aCommand) {
	TNorFlashRun run = reinterpret_cast<TNorFlashRun>(KHwNorPage);
	return run(&aCommand);
}
