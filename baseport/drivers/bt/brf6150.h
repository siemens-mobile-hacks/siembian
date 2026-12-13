#ifndef SIMBA_BRF6150_H
#define SIMBA_BRF6150_H

#include <d32comm.h>

class TBrf6150 {
public:
	TPtrC8 Start();
	TPtrC8 NextCommandL(TUint aOpcode, const TDesC8& aData);
	TBps iRate;

private:
	enum TStage { EReset, EVersion, EPatch, EVerify };
	TStage iStage;
	TUint iOffset;
};

#endif
