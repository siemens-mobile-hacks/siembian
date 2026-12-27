#ifndef __PMB8876_ASSP_H__
#define __PMB8876_ASSP_H__

#include <assp.h>
#include <pmb8876_boot.h>
#include <pmb8876_clock_client.h>
#include <pmb8876_norflash.h>

class NTimerQ;

enum TPmb8876Clock {
	EClockDsp = 1u << 0,
	EClockCamif = 1u << 12,
	EClockDif = 1u << 13,
	EClockMmc = 1u << 16,
	EClockI2c = 1u << 19,
	EClockSim = 1u << 20,
	EClockUsart0 = 1u << 22,
	EClockUsart1 = 1u << 23,
	EClockL1 = 1u << 30
};

struct TAdcStep {
	TUint32 iControl;
	TInt iSettleNs;
	TInt* iSample;
};

class Pmb8876Assp : public Asic {
public:
	IMPORT_C Pmb8876Assp();
public:
	IMPORT_C virtual TMachineStartupType StartupReason();
	IMPORT_C virtual void Init1();
	IMPORT_C virtual void Init3();
	IMPORT_C virtual void DebugOutput(TUint aChar);
	IMPORT_C virtual void Idle();
	IMPORT_C virtual TInt MsTickPeriod();
	IMPORT_C virtual TUint32 NanoWaitCalibration();
public:
	IMPORT_C static TUint CpuClockInKHz();
	IMPORT_C static TInt ClockSnapshot(TClockNodeInfo* aNodes, TInt& aCount);
	IMPORT_C static TUint16 RunNorCommand(TUint aChipSelect, TNorCommand& aCommand);
	IMPORT_C static TInt ReadNorCfi(TUint aChipSelect, TPhysAddr aBase, TUint16* aData, TInt aWords);
	IMPORT_C static TInt ReadNorUserOtp(TUint aChipSelect, TPhysAddr aBase, TUint16* aData, TInt aWords);
	IMPORT_C static const TPmb8876BootData& BootData();
	IMPORT_C static void SetClockActive(TPmb8876Clock aClock, TBool aActive);
	IMPORT_C static TInt ClaimDebugUart();
	IMPORT_C static void ReleaseDebugUart();
	IMPORT_C static TInt MeasureAdcSequence(const TAdcStep* aSteps, TInt aCount);
	IMPORT_C static TInt MeasureAdc(TUint32 aControl, TInt aSettleNs);
protected:
	TBool iAlarmStartup;
	IMPORT_C virtual void MsTick();
	IMPORT_C void InitSleep();
	virtual TInt WatchdogSleepLimit(TUint32& aElapsedUs) = 0;
	virtual void CorrectWatchdog(TUint32 aElapsedUs, TInt aFrames) = 0;
private:
	static void MsTimerTick(TAny* aAssp);
	NTimerQ* iTimerQ;
};

#endif
