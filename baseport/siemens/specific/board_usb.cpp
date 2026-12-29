#include <accessory.h>
#include <pasic.h>
#include <pmb8876_usb.h>

const TUint16 KUsbBoardVendorId = 0x1209;
const TUint16 KUsbBoardProductId = 0x0001;

TInt UsbBoardSetTransceiverPower(TBool aOn) {
	return Pasic::SetVoltage(EPasicVregusb, aOn ? 1 : 0);
}

TInt UsbBoardSetPullUp(TBool aOn) {
	return Pasic::SetVoltage(EPasicUsbHs1, aOn ? 1 : 0);
}

TInt UsbBoardSubscribeCable(TDfc& aChanged) {
	return AccessoryPort::Subscribe(aChanged);
}

void UsbBoardUnsubscribeCable(TDfc& aChanged) {
	AccessoryPort::Unsubscribe(aChanged);
}

TBool UsbBoardIsCablePowered() {
	return AccessoryPort::State().iAccessory == EWiredUsbPowered;
}
