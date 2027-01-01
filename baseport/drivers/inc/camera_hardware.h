#ifndef __CAMERA_HARDWARE_H__
#define __CAMERA_HARDWARE_H__

#include <kernel/kernel.h>

struct TCameraFrameSize {
	TInt iWidth;
	TInt iHeight;
};

// The control bus of a sensor. The calls block.
class MCameraBus {
public:
	virtual TInt Transfer(TUint8 aAddress, TDes8& aWrite, TDes8* aRead) = 0;
};

class MCameraSensor {
public:
	// The frame that the sensor sends to the port
	virtual const TCameraFrameSize& FrameSize() const = 0;
	// Checks the identity of the sensor
	virtual TInt StartSetup(MCameraBus& aBus) = 0;
	// Call again after aDelayMs, until it is 0
	virtual TInt ContinueSetup(MCameraBus& aBus, TInt& aDelayMs) = 0;
	virtual TInt ShowColorBars(MCameraBus& aBus) = 0;
};

// The supplies, the clock and the control bus of the camera module
class DCameraBoard : public DBase, public MCameraBus {
public:
	// Implemented by the board
	static DCameraBoard* New();
	// The module needs aSettleMs before the next step
	virtual TInt PowerOn(TInt& aSettleMs) = 0;
	virtual TInt StartClock(TInt& aSettleMs) = 0;
	// Starts the setup of the sensor that answers
	virtual TInt FindSensor() = 0;
	virtual void PowerOff() = 0;
	// The sensor that FindSensor found
	virtual MCameraSensor& Sensor() = 0;
};

// The port that scales a frame of the sensor and stores it as planar YUV 4:2:0
class DCameraPort : public DBase {
public:
	// Implemented by the SoC
	static DCameraPort* New();
	// aFrame runs when a capture ends
	virtual TInt Open(TDfc& aFrame) = 0;
	virtual TInt Capture(const TCameraFrameSize& aFrame, const TCameraFrameSize& aSource) = 0;
	// Writes the captured frame to a descriptor of aClient. The frame stays until the next capture.
	virtual TInt Read(DThread* aClient, TAny* aOutput) = 0;
	virtual void Stop() = 0;
	virtual void Close() = 0;
};

#endif
