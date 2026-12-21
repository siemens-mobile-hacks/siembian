#ifndef CAMERA_SENSOR_H
#define CAMERA_SENSOR_H

#include <kernel/kernel.h>
#include <pmb8876_clock_client.h>

class TCameraBoard {
public:
	TInt PowerOn();
	TInt StartClock();
	void PowerOff();
	static TInt Transfer(TUint8 aAddress, TDes8& aWrite, TDes8* aRead);
private:
	TUint32 iPins[11];
	TUint32 iPower;
	TUint32 iClock;
	RPmb8876Clock iXclk;
	RPmb8876IdleConstraint iIdle;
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
