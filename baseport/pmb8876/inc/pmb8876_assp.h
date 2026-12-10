// PMB8876 (S-Gold2) ASSP: the Asic functions common to every PMB8876 board, as template_assp's TemplateAssp
// provides them. A variant derives its board class from Pmb8876Assp and adds VariantHal() and
// MachineConfiguration().

#ifndef __PMB8876_ASSP_H__
#define __PMB8876_ASSP_H__

#include <assp.h>

class Pmb8876Assp : public Asic
	{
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
private:
	static void MsTimerTick(TAny* aTimerQ);
	};

#endif
