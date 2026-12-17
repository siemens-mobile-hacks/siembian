#ifndef __PMB8876_ASSP_H__
#define __PMB8876_ASSP_H__

#include <assp.h>
#include <pmb8876_norflash.h>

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
	IMPORT_C virtual TInt SystemTimeInSecondsFrom2000(TInt& aTime);
	IMPORT_C virtual TInt SetSystemTimeInSecondsFrom2000(TInt aTime);
	IMPORT_C virtual TUint32 NanoWaitCalibration();
public:
	virtual void WaitForRtcOscillator(TUint32 aDelayUs) = 0;
	IMPORT_C TInt SetPowerOnAlarm(TInt aSecondsFrom2000);
	IMPORT_C static TUint CpuClockInKHz();
	IMPORT_C static TUint16 RunNorCommand(TNorCommand& aCommand);
	IMPORT_C static TUint32 NorFlashSize();
	IMPORT_C static TInt ClaimDebugUart();
	IMPORT_C static void ReleaseDebugUart();
	IMPORT_C static TInt MeasureAdcSequence(const TAdcStep* aSteps, TInt aCount);
	IMPORT_C static TInt MeasureAdc(TUint32 aControl, TInt aSettleNs);
protected:
	TBool iAlarmStartup;
	IMPORT_C virtual void MsTick();
	IMPORT_C virtual TInt MsTickIdleLimit();
	IMPORT_C virtual void MsTicksSkipped(TInt aTicks);
private:
	static void MsTimerTick(TAny* aAssp);
	void SleepTickless(TInt aTicks);
private:
	TAny* iTimerQ;
};

#endif
