#ifndef __PMB8876_ASSP_H__
#define __PMB8876_ASSP_H__

#include <assp.h>
#include <pmb8876_boot.h>
#include <pmb8876_clock_client.h>

class NTimerQ;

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
	IMPORT_C static const TPmb8876BootData& BootData();
	// Lets the next idle period use the deep sleep once
	IMPORT_C static void AllowDeepSleep();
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
