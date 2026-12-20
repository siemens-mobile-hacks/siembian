#ifndef SG_CAMERA_H
#define SG_CAMERA_H

#include <e32cmn.h>

_LIT(KCameraDevice, "SgCamera");

enum TCameraControl {
	ECameraPowerOff,
	ECameraReserve,
	ECameraHandle
};

enum TCameraRequest {
	ECameraPowerOn,
	ECameraCapture
};

enum TCameraSize {
	ECameraQvga,
	ECameraVga,
	ECameraSxga
};

#ifndef __KERNEL_MODE__
#include <e32std.h>

class RSgCamera : public RBusLogicalChannel {
public:
	TInt Open(TInt aHandle = 0) {
		TInt r = DoCreate(KCameraDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
		if (r != KErrNone)
			return r;
		r = DoControl(ECameraReserve, reinterpret_cast<TAny*>(aHandle));
		if (r != KErrNone)
			Close();
		return r;
	}
	TInt CameraHandle() {
		return DoControl(ECameraHandle);
	}
	void PowerOn(TRequestStatus& aStatus, TBool aColorBars = EFalse) {
		DoRequest(ECameraPowerOn, aStatus, NULL, reinterpret_cast<TAny*>(aColorBars));
	}
	TInt PowerOff() {
		return DoControl(ECameraPowerOff);
	}
	void Capture(TRequestStatus& aStatus, TCameraSize aSize, TDes8& aI420) {
		DoRequest(ECameraCapture, aStatus, &aI420, reinterpret_cast<TAny*>(aSize));
	}
	void Cancel() {
		DoCancel(KMaxTInt);
	}
};
#endif

#endif
