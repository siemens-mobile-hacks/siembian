#include <drivers/mmccd_ifc.h>
#include <pmb8876.h>
#include <pmb8876_mci.h>

const TInt KMmcVccEnPin = GPIO_CLKOUT0;
const TUint32 KOcr2V8To2V9 = KBit16;
const TUint32 KOcr2V9To3V0 = KBit17;

static const TMciSupply KCardSupply = {KOcr2V8To2V9 | KOcr2V9To3V0, 100000};

const TMciSupply& MciBoardSupply() {
	return KCardSupply;
}

void MciBoardSetPower(TBool aOn) {
	GPIO_PIN(KMmcVccEnPin) = GPIO_PS_MANUAL | GPIO_DIR_OUT | (aOn ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
}

// EL71 and E71 have no hot plug, so the first access finds out for good whether there is a card.
DMMCMediaChange* MciBoardNewMediaChange(TInt aMcId) {
	return new DMMCEmbeddedMediaChange(aMcId);
}
