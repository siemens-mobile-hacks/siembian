#ifndef __PMB8876_DSP_ROM_H__
#define __PMB8876_DSP_ROM_H__

#include <e32cmn.h>

// Addresses inside mask ROM 0801. The comments name the ROM code that uses them.
const TUint16 KRomJobTable = 0x519d;		// data, P:DAC3 fills it, P:4763 reads the entry of a job
const TUint16 KRomJobCount = 0x6a;
const TUint16 KRomUnusedJob = 0xdafb;		// program, a lone ret
const TUint16 KRomFreeStart = 0x1a59;		// program RAM that P:002D fills at startup and nothing uses
const TUint16 KRomFreeEnd = 0x1fc0;
const TUint16 KRomPendingJobs = 0x7dd2;		// data, P:491A and P:49A1 clear the bit of a finished PCM job
const TUint16 KRomBandPassHistory = 0xed80;	// data, P:CB54
const TUint16 KRomLowPassHistory = 0x5c25;	// data, P:CB67

#endif
