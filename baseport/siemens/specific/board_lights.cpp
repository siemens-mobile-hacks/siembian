#include <kernel/kern_priv.h>
#include <notification_light.h>
#include <pasic.h>
#include <pmb8876.h>
#include <siemens_board.h>

EXPORT_C TInt BoardSetNotificationLight(TBool aOn) {
	if (static_cast<SiemensBoard*>(Arch::TheAsic())->iModel->iNotificationLight == ENotificationLightPasicSli)
		return Pasic::SetSliMode(aOn ? 1 : 0);
	GPIO_PIN(GPIO_USART1_TXD) = GPIO_PS_MANUAL | GPIO_DIR_OUT | (aOn ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
	return KErrNone;
}
