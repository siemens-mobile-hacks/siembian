#ifndef __SIEMENS_BOARD_H__
#define __SIEMENS_BOARD_H__

#include <pmb8876_assp.h>

// Where the PMIC enables the boost converter of the lights: a phone firmware build constant
enum TVboostTopology {
	EVboostLightControl = 1,
	EVboostSupplyEnable = 2
};

const TInt KHwidEl71 = 0x28;
const TInt KHwidE71 = 0x2D;

TInt SiemensBatteryInit(TInt aHwid);

// What the phone firmware decides by HWID
struct TSiemensModel {
	TInt iHwid;
	const char* iName;
	TVboostTopology iVboostTopology;
	TBool iPasicVsimregBOff;
	TBool iLightBoostBeforeLevel;
};

class SiemensBoard : public Pmb8876Assp {
public:
	SiemensBoard();
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
	virtual void Init1();
	virtual void Init3();
	virtual void WaitForRtcOscillator(TUint32 aDelayUs);
	virtual void RequestRestart();
	virtual void StartTerminalWatchdog();
public:
	TInt iHwid;
	TBool iBluetooth;
	TInt iBand;
	const TSiemensModel* iModel;
	TBool iStartRequested;
protected:
	virtual void MsTick();
	virtual TInt MsTickIdleLimit();
	virtual void MsTicksSkipped(TInt aTicks);
private:
	void ReadHardwareId();
	void ToggleWatchdog();
private:
	TUint32 iWatchdogTime;
	TInt iWatchdogPeriodUs;
	TInt iWatchdogElapsedUs;
	TBool iRestartRequested;
};

#endif
