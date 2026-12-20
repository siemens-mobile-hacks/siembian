#ifndef CAMERA_SENSOR_H
#define CAMERA_SENSOR_H

#include <kernel/kernel.h>

class TCameraBoard {
public:
	TInt PowerOn();
	void StartClock();
	void PowerOff();
	static TInt Transfer(TUint8 aAddress, TDes8& aWrite, TDes8* aRead);
private:
	TUint32 iPins[11];
	TUint32 iPower;
	TUint32 iClock;
	TUint32 iCgu;
};

class TOv9650 {
public:
	static TInt Probe();
	static TInt ColorBars();
	TInt InitializeNext(TInt& aDelayMs);
private:
	TUint iIndex;
};

#endif
