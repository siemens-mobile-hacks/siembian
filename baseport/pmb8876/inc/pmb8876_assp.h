#ifndef __PMB8876_ASSP_H__
#define __PMB8876_ASSP_H__

#include <assp.h>
#include <pmb8876_norflash.h>

class NTimerQ;

enum TPmb8876Clock {
	EClockCamif = 1u << 12,
	EClockUsart0 = 1u << 22,
	EClockUsart1 = 1u << 23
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
	IMPORT_C virtual TInt SystemTimeInSecondsFrom2000(TInt& aTime);
	IMPORT_C virtual TInt SetSystemTimeInSecondsFrom2000(TInt aTime);
	IMPORT_C virtual TUint32 NanoWaitCalibration();
public:
	IMPORT_C TInt SetPowerOnAlarm(TInt aSecondsFrom2000);
	IMPORT_C static TUint CpuClockInKHz();
	IMPORT_C static TUint16 RunNorCommand(TNorCommand& aCommand);
	IMPORT_C static TUint32 NorFlashSize();
	IMPORT_C static void SetClockActive(TPmb8876Clock aClock, TBool aActive);
	IMPORT_C static TInt ClaimDebugUart();
	IMPORT_C static void ReleaseDebugUart();
	IMPORT_C static TInt MeasureAdcSequence(const TAdcStep* aSteps, TInt aCount);
	IMPORT_C static TInt MeasureAdc(TUint32 aControl, TInt aSettleNs);
protected:
	TBool iAlarmStartup;
	IMPORT_C virtual void MsTick();
private:
	static void MsTimerTick(TAny* aAssp);
	NTimerQ* iTimerQ;
};

#endif
