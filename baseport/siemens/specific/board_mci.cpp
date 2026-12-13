#include <drivers/mmccd_ifc.h>
#include <pmb8876.h>
#include <pmb8876_mci.h>

// EL71 and E71 route MMCI_CD to DAT3, which is low with the card supply off.
const TUint32 KMciBoardFlags = TMMCMachineInfo::EProbeOnAccess;
const TInt KMmcVccEnPin = GPIO_CLKOUT0;

void MciBoardSetPower(TBool aOn) {
	GPIO_PIN(KMmcVccEnPin) = GPIO_PS_MANUAL | GPIO_DIR_OUT | (aOn ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
}

DMMCMediaChange* MciBoardNewMediaChange(TInt aMcId) {
	return new DMMCEmbeddedMediaChange(aMcId);
}
