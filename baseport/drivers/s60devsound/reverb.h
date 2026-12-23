#ifndef SIMBA_REVERB_H
#define SIMBA_REVERB_H

#include "playback.h"

class CReverb : public CBase {
public:
	static TBool Valid(const TReverb& aRoom);
	void Configure(const TReverb& aRoom, TInt aRate);
	void Process(TInt32* aOutput, TInt aBlocks);
private:
	struct TComb {
		TInt16 iSamples[2048];
		TInt iLength;
		TInt iPosition;
		TInt iLow;
		TInt iFeedback;
	};
	TComb iComb[4];
	TInt16 iInput[8192];
	TInt iPosition;
	TInt iEarly;
	TInt iLate;
	TInt iEarlyGain;
	TInt iLateGain;
	TInt iDiffusion;
	TInt iDamping;
	TInt iHighGain;
	TInt iLow;
};

#endif
