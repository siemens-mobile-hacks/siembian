#ifndef __PASIC_H__
#define __PASIC_H__

#include <e32def.h>

// Supply numbers and voltage codes are those of the phone firmware
enum TPasicSupply {
	EPasicVreg1 = 0x00,
	EPasicVreg2bLevel = 0x01,
	EPasicVreg2b = 0x02,
	EPasicVreg2a = 0x03,
	EPasicVreg3 = 0x04,
	EPasicVaudregA = 0x05,
	EPasicVaudregB = 0x06,
	EPasicVregmem1 = 0x07,
	EPasicVregmem2 = 0x08,
	EPasicVsimregA = 0x09,
	EPasicVsimregB = 0x0A,
	EPasicVrf1 = 0x0B,
	EPasicVrf2 = 0x0C,
	EPasicVrf3 = 0x0D,
	EPasicVboost = 0x0E,
	EPasicVregusb = 0x10,
	EPasicUsbHs1 = 0x11,
	EPasicMicBias = 0x12
};

enum TPasicTurnoffReason {
	EPasicNoReasonStored = 1,
	EPasicUndervoltageVbatt,
	EPasicUndervoltageReg3,
	EPasicUndervoltageReg2a,
	EPasicUndervoltageReg1,
	EPasicShutdownByRegister,
	EPasicWatchdogMinTime,
	EPasicWatchdogMaxTime,
	EPasicOvervoltageVbatt
};

enum TPasicControlOutput {
	EPasicOutport,
	EPasicLightControl0,
	EPasicLightControl2
};

enum TPasicConverter {
	EPasicAdc,
	EPasicDac
};

// Where the chip enables the boost converter of the lights
enum TPasicVboostControl {
	EPasicVboostByLightControl,
	EPasicVboostBySupplyEnable
};

struct TPasicConfig {
	TPasicVboostControl iVboostControl;
	TBool iVregmem2Off;
	TBool iLightBoostBeforeLevel;
};

const TPasicConfig& PasicBoardConfig();

class Pasic {
public:
	IMPORT_C static TInt SetVoltage(TPasicSupply aSupply, TInt aCode);
	IMPORT_C static TInt KeyClick(TUint8 aGain, TUint8 aLevel, TUint8 aModulation, TUint8 aDuration);
	IMPORT_C static TInt SetSampleRate(TPasicConverter aConverter, TInt aCode);
	IMPORT_C static TInt SetAudioMux(TInt aPath, TUint8 aValue);
	IMPORT_C static TInt ControlPushPullAmplifier(TInt aPath, TInt aEnable, TInt aSource);
	IMPORT_C static TInt SetRegister(TUint aRegister, TUint8 aValue);
	IMPORT_C static TUint8 Register(TUint aRegister);
	IMPORT_C static TInt SetLightControl(TBool aLed1, TBool aLed2, TBool aLed3);
	IMPORT_C static TInt SetLight(TInt aChannel, TInt aPercent);
	IMPORT_C static TInt SetLightMaster(TBool aEnable);
	IMPORT_C static TInt SetVibra(TInt aLevel);
	IMPORT_C static TInt SetSliMode(TInt aMode);
	IMPORT_C static TInt SetOutportMode(TInt aMode);
	IMPORT_C static TInt SetControlOutput(TPasicControlOutput aOutput, TBool aHigh);
	IMPORT_C static TInt SetWatchdogTimeout(TInt aSeconds);
	IMPORT_C static TInt ReadTurnoffReason(TPasicTurnoffReason& aReason);
	IMPORT_C static TInt ReadChargerPresent(TBool& aPresent);
	IMPORT_C static TInt ReadUsbPresent(TBool& aPresent);
	IMPORT_C static TInt PowerOff();
};

#endif
