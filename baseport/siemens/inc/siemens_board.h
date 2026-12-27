#ifndef __SIEMENS_BOARD_H__
#define __SIEMENS_BOARD_H__

#include <pmb8876_assp.h>
#include "siemens_wadog.h"

const TUint KNorChipSelect = 0;
const TPhysAddr KNorBase = 0xA0000000;

struct TSiemensBootData {
	TUint32 iWatchdogTime;
};

struct TGaugeProfile;
struct TPasicConfig;

enum TSiemensNotificationLight {
	ENotificationLightUsart1Txd,
	ENotificationLightPasicSli
};

enum TSiemensPanel {
	EPanelL5F30007T,
	EPanelJbt6k71,
	EPanelPd161971a
};

enum TSiemensAudio {
	EAudioEl71,
	EAudioE71
};

TInt SiemensBatteryInit(const TGaugeProfile& aProfile);

// What the phone firmware decides by HWID
struct TSiemensModel {
	TInt iHwid;
	const char* iName;
	TInt iSliderOpenPin;
	TSiemensNotificationLight iNotificationLight;
	TSiemensPanel iPanelWithCdBridge;
	TSiemensAudio iAudio;
	const TGaugeProfile* iGaugeProfile;
	const TPasicConfig* iPasic;
};

class SiemensBoard : public Pmb8876Assp {
public:
	SiemensBoard();
	virtual TInt VariantHal(TInt aFunction, TAny* a1, TAny* a2);
	virtual TPtr8 MachineConfiguration();
	virtual void Init1();
	virtual void Init3();
	virtual TInt SystemTimeInSecondsFrom2000(TInt& aTime);
	virtual TInt SetSystemTimeInSecondsFrom2000(TInt aTime);
	virtual TInt SetPowerOnAlarm(TInt aSecondsFrom2000);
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
	virtual TInt WatchdogSleepLimit(TUint32& aElapsedUs);
	virtual void CorrectWatchdog(TUint32 aElapsedUs, TInt aFrames);
private:
	void ReadHardwareId();
	void ToggleWatchdog();
private:
	TPmWadog iWatchdog;
};

#endif
