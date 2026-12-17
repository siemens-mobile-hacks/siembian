#include <kernel/kern_priv.h>
#include <notification_light.h>
#include <pasic.h>
#include <pmb8876.h>
#include <siemens_board.h>

TInt BoardSetNotificationLight(TBool aOn) {
	switch (static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid) {
		case KHwidEl71:
			GPIO_PIN(GPIO_USART1_TXD) = GPIO_PS_MANUAL | GPIO_DIR_OUT | (aOn ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
			return KErrNone;
		case KHwidE71:
			return Pasic::SetSliMode(aOn ? 1 : 0);
		default:
			return KErrNotSupported;
	}
}
