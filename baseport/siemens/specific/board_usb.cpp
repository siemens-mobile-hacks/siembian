#include <accessory.h>
#include <pasic.h>
#include <pmb8876_usb.h>

TInt UsbBoardSetTransceiverPower(TBool aOn) {
	return Pasic::SetVoltage(EPasicVregusb, aOn ? 1 : 0);
}

TInt UsbBoardSetPullUp(TBool aOn) {
	return Pasic::SetVoltage(EPasicUsbHs1, aOn ? 1 : 0);
}

TInt UsbBoardSubscribeCable(TDfc& aChanged) {
	return PhyWas::Subscribe(aChanged);
}

void UsbBoardUnsubscribeCable(TDfc& aChanged) {
	PhyWas::Unsubscribe(aChanged);
}

TBool UsbBoardIsCablePowered() {
	return PhyWas::State().iAccessory == EWiredUsbPowered;
}
