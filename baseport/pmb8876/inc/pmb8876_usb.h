#ifndef __PMB8876_USB_H__
#define __PMB8876_USB_H__

#include <e32def.h>

class TDfc;

extern const TUint16 KUsbBoardVendorId;
extern const TUint16 KUsbBoardProductId;

// The supplies are switched over I2C, so these calls block.
TInt UsbBoardSetTransceiverPower(TBool aOn);
TInt UsbBoardSetPullUp(TBool aOn);

TInt UsbBoardSubscribeCable(TDfc& aChanged);
void UsbBoardUnsubscribeCable(TDfc& aChanged);
TBool UsbBoardIsCablePowered();

#endif
