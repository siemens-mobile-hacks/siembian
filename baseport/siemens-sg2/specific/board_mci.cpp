#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_mci.h>

// MMC_VCC_EN switches the card supply; MMC_CD reads low with a card in the slot (pmb887x-emu bsp/unit/mmci/sdcard.c)
const TInt KMmcVccEnPin = GPIO_CLKOUT0;
const TInt KMmcCdPin = GPIO_FCDP_RB;

void MciBoardSetPower(TBool aOn) {
	GPIO_PIN(KMmcVccEnPin) = GPIO_PS_MANUAL | GPIO_DIR_OUT | (aOn ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
}

TBool MciBoardCardPresent() {
	GPIO_PIN(KMmcCdPin) = GPIO_PS_MANUAL | GPIO_DIR_IN;
	return (GPIO_PIN(KMmcCdPin) & GPIO_DATA) == GPIO_DATA_LOW;
}
