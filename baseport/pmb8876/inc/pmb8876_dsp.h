#ifndef __PMB8876_DSP_H__
#define __PMB8876_DSP_H__

#include <e32cmn.h>

const TUint16 KDspSharedBase = 0xd000;

struct TPmb8876DspVersion {
	TUint16 iMaskRom;
	TUint16 iSubsystem;
};

// A user program in the format of the boot ROM, for one revision of the mask ROM
struct TPmb8876DspProgram {
	TUint16 iMaskRom;
	const TUint8* iCode;
	TInt iBytes;
};

class Pmb8876Dsp {
public:
	// aInterrupt runs as a DFC after interrupts 1 and 3 of the DSP
	static TInt Start(const TPmb8876DspProgram* aPrograms, TInt aCount, TDfcFn aInterrupt);
	static TInt Restart();
	static TInt GetVersion(TPmb8876DspVersion& aVersion);
	static TInt CheckRuntime();
	static TInt Command(TInt aPipe, TUint16 aCommand, const TUint16* aParams, TInt aWords);
	static TInt ReadData(TUint16 aAddress, TUint16* aResult, TInt aWords);
};

#endif
