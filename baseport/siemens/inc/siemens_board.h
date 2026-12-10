#ifndef __SIEMENS_BOARD_H__
#define __SIEMENS_BOARD_H__

#include <pmb8876_assp.h>

class SiemensBoard : public Pmb8876Assp {
public:
	virtual void Init1();
	virtual void Init3();
public:
	TInt iHwid;
	TBool iBluetooth;
	TInt iBand;
protected:
	virtual void MsTick();
private:
	void ReadHardwareId();
private:
	TInt iWatchdogTicks;
};

#endif
