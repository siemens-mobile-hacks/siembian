#ifndef __PMB8876_INIT_H__
#define __PMB8876_INIT_H__

#include <pmb887x.h>
#include <pmb8876_regs.h>
#include <pmb8876_boot.h>
#include <pmb8876_clock.h>
#include <pmb8876_map.h>

// The shortest intervals the SDRAM chip needs, but iRefreshNs is the longest one
struct TSdramTimings {
	TUint32 iClNs;
	TUint32 iRcdNs;
	TUint32 iRpNs;
	TUint32 iRfcNs;
	TUint32 iRasNs;
	TUint32 iRefreshNs;
};

extern "C" {

void Pmb8876StopWatchdog();
TUint32 Pmb8876ProbeSdram();
TUint32 Pmb8876SdramSize();
void Pmb8876SetSdramTimings(const TSdramTimings& aTimings);
void Pmb8876FindFlash(TPmb8876BootData& aBoot);
void Pmb8876SetFlashTimings(TPmb8876BootData& aBoot);
void Pmb8876StartPll();
void Pmb8876StartDebugUart(TUint32 aBaudRate);
void Pmb8876WriteDebugChar(TUint32 aUsart, TUint32 aChar);
TPmb8876BootData* BoardInitialiseHardware(TUint32 aRomAddress);

}

#endif
