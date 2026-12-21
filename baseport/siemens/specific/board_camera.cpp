#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <pmb8876_i2c.h>
#include <drivers/iic_channel.h>
#include <siemens_board.h>
#include "sensor.h"

__ASSERT_COMPILE(GPIO_CIF_VSYNC - GPIO_CIF_D0 + 1 == 11);

TInt TCameraBoard::PowerOn() {
	TInt hwid = static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid;
	if (hwid != KHwidE71 && hwid != KHwidEl71)
		return KErrNotSupported;

	TInt r = iXclk.Open(EClkOut2);
	if (r != KErrNone)
		return r;
	iIdle.SetMaxDepth(EClockWfi);
	iPower = GPIO_PIN(GPIO_CIF_PD);
	iClock = GPIO_PIN(GPIO_CLKOUT2);
	for (TInt pin = GPIO_CIF_D0; pin <= GPIO_CIF_VSYNC; ++pin)
		iPins[pin - GPIO_CIF_D0] = GPIO_PIN(pin);
	GPIO_PIN(GPIO_CIF_PD) = GPIO_PS_MANUAL | GPIO_DIR_OUT | GPIO_DATA_HIGH | GPIO_PPEN_PUSHPULL;
	return KErrNone;
}

TInt TCameraBoard::StartClock() {
	TInt r = iXclk.Enable(TClockRate::Exact(12000000));
	if (r != KErrNone)
		return r;
	for (TInt pin = GPIO_CIF_D0; pin <= GPIO_CIF_D7; ++pin)
		GPIO_PIN(pin) = GPIO_IS_ALT0 | GPIO_OS_ALT0;
	GPIO_PIN(GPIO_CIF_PCLK) = GPIO_IS_ALT0;
	GPIO_PIN(GPIO_CIF_HSYNC) = GPIO_IS_ALT0;
	GPIO_PIN(GPIO_CIF_VSYNC) = GPIO_IS_ALT0;
	GPIO_PIN(GPIO_CLKOUT2) = GPIO_OS_ALT0 | GPIO_PS_ALT;
	return KErrNone;
}

void TCameraBoard::PowerOff() {
	GPIO_PIN(GPIO_CLKOUT2) = iClock;
	iXclk.Close();
	GPIO_PIN(GPIO_CIF_PD) = iPower;
	for (TInt pin = GPIO_CIF_D0; pin <= GPIO_CIF_VSYNC; ++pin)
		GPIO_PIN(pin) = iPins[pin - GPIO_CIF_D0];
	iIdle.Clear();
}

TInt TCameraBoard::Transfer(TUint8 aAddress, TDes8& aWrite, TDes8* aRead) {
	TInt busId = 0;
	SET_BUS_TYPE(busId, DIicBusChannel::EI2c);
	SET_CHAN_NUM(busId, 0);
	SET_SLAVE_ADDR(busId, aAddress);
	TPckgBuf<TPmb8876I2cConfig> header;
	header().iAddrType = EI2cAddr7Bit;
	header().iClkSpeedHz = 0;
	header().iEndianness = ELittleEndian;
	header().iTimeoutPeriod = 100;
	header().iClock.iId = GPIO_T_OUT11;
	header().iClock.iMode = GPIO_IS_ALT3 | GPIO_OS_ALT3 | GPIO_DATA_HIGH | GPIO_PPEN_OPENDRAIN;
	header().iData.iId = GPIO_T_OUT9;
	header().iData.iMode = GPIO_IS_ALT1 | GPIO_OS_ALT1 | GPIO_DATA_HIGH | GPIO_PPEN_OPENDRAIN;
	TIicBusTransfer write(TIicBusTransfer::EMasterWrite, 8, &aWrite);
	TIicBusTransaction transaction(&header, &write);
	if (!aRead)
		return IicBus::QueueTransaction(busId, &transaction);

	TIicBusTransfer read(TIicBusTransfer::EMasterRead, 8, aRead);
	write.LinkAfter(&read);
	return IicBus::QueueTransaction(busId, &transaction);
}
