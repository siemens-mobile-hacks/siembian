#ifndef __SIEMENS_BOARD_H__
#define __SIEMENS_BOARD_H__

#include <pmb8876_assp.h>

// Where the PMIC enables the boost converter of the lights: a phone firmware build constant
enum TVboostTopology {
	EVboostLightControl = 1,
	EVboostSupplyEnable = 2
};

void SiemensBatteryInit(TInt aHwid);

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
	SiemensBoard(const TSiemensModel* aModels, TInt aModelCount);
	virtual void Init1();
	virtual void Init3();
	virtual void RequestRestart();
	virtual void StartTerminalWatchdog();
public:
	TInt iHwid;
	TBool iBluetooth;
	TInt iBand;
	const TSiemensModel* iModel;
protected:
	virtual void MsTick();
	virtual TInt MsTickIdleLimit();
	virtual void MsTicksSkipped(TInt aTicks);
private:
	void ReadHardwareId();
	void ToggleWatchdog();
private:
	const TSiemensModel* iModels;
	TInt iModelCount;
	TInt iWatchdogPeriodUs;
	TInt iWatchdogElapsedUs;
	TBool iRestartRequested;
};

#endif
