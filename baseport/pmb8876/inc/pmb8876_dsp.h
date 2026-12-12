#ifndef __PMB8876_DSP_H__
#define __PMB8876_DSP_H__

#include <e32cmn.h>

struct TPmb8876DspVersion {
	TUint16 iMaskRom;
	TUint16 iSubsystem;
};

class Pmb8876Dsp {
public:
	IMPORT_C static TInt GetVersion(TPmb8876DspVersion& aVersion);
	IMPORT_C static TInt CheckRuntime();
	IMPORT_C static TInt ReadData(TUint16 aAddress, TUint16* aResult, TInt aWords);
};

TBool DspBoardSupported();
TPtrC8 DspBoardFirmware(TUint16 aMask);

#endif
