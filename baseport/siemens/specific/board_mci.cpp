#include <drivers/mmccd_ifc.h>
#include <pmb8876.h>
#include <pmb8876_mci.h>

const TInt KMmcVccEnPin = GPIO_CLKOUT0;

void MciBoardSetPower(TBool aOn) {
	GPIO_PIN(KMmcVccEnPin) = GPIO_PS_MANUAL | GPIO_DIR_OUT | (aOn ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
}

// EL71 and E71 have no hot plug, so the first access finds out for good whether there is a card.
DMMCMediaChange* MciBoardNewMediaChange(TInt aMcId) {
	return new DMMCEmbeddedMediaChange(aMcId);
}
