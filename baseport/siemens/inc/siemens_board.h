#ifndef __SIEMENS_BOARD_H__
#define __SIEMENS_BOARD_H__

#include <pmb8876_assp.h>

const TInt KSiemensHwidE71 = 0x2D;

// Where the PMIC enables the boost converter of the lights: a phone firmware build constant
enum TVboostTopology {
	EVboostLightControl = 1,
	EVboostSupplyEnable = 2
};

class SiemensBoard : public Pmb8876Assp {
public:
	virtual void Init1();
	virtual void Init3();
public:
	TInt iHwid;
	TBool iBluetooth;
	TInt iBand;
	TVboostTopology iVboostTopology;
protected:
	virtual void MsTick();
private:
	void ReadHardwareId();
private:
	TInt iWatchdogTicks;
};

#endif
