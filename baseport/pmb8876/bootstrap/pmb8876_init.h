#ifndef __PMB8876_INIT_H__
#define __PMB8876_INIT_H__

#include <pmb887x.h>
#include <pmb8876_regs.h>
#include <pmb8876_clock.h>

extern "C" {

void Pmb8876StopWatchdog();
void Pmb8876StartFlash(TUint32 aChipSelect, TUint32 aBase, TUint32 aSize, TUint32 aBusCon);
void Pmb8876StartSdram(TUint32 aBase, TUint32 aSize, TUint32 aBusCon, TUint32 aRefresh, TUint32 aMode,
	TUint32 aControl, TUint32 aAltControl);
void Pmb8876StartPll();
void Pmb8876StartDebugUart(TUint32 aBaudRate);
void Pmb8876WriteDebugChar(TUint32 aUsart, TUint32 aChar);
TUint32 BoardInitialiseHardware(TUint32 aRomAddress);

}

#endif
