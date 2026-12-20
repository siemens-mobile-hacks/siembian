#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <pasic.h>
#include "sensor.h"

DECLARE_STANDARD_EXTENSION() {
	TUint32 clock = GPIO_PIN(GPIO_I2C_SCL);
	TUint32 data = GPIO_PIN(GPIO_I2C_SDA);
	TUint32 power = GPIO_PIN(GPIO_CIF_PD);
	GPIO_PIN(GPIO_I2C_SCL) = (clock & ~GPIO_PDPU) | GPIO_PDPU_PULLUP;
	GPIO_PIN(GPIO_I2C_SDA) = (data & ~GPIO_PDPU) | GPIO_PDPU_PULLUP;
	TBuf8<1> address;
	address.Append(0x0a);
	TInt r = TCameraBoard::Transfer(0x30, address, NULL);
	TBool restored = (GPIO_PIN(GPIO_I2C_SCL) & GPIO_PDPU) == GPIO_PDPU_PULLUP &&
		(GPIO_PIN(GPIO_I2C_SDA) & GPIO_PDPU) == GPIO_PDPU_PULLUP;
	TBool present;
	TInt pmic = Pasic::ReadUsbPresent(present);
	GPIO_PIN(GPIO_I2C_SCL) = clock;
	GPIO_PIN(GPIO_I2C_SDA) = data;
	Kern::Printf("Camera bus NACK %d restored %d PMIC %d", r, restored, pmic);
	if (r != KErrNotFound || !restored || pmic != KErrNone || GPIO_PIN(GPIO_CIF_PD) != power)
		return KErrCorrupt;
	return KErrNone;
}
