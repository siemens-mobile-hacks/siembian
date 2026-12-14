#ifndef __SPLIT_HISTORY_H__
#define __SPLIT_HISTORY_H__

#include "split_eq.h"
#include "equalizer.h"

class TSplitHistory {
public:
	static const TInt KWords = 640;
	void Process(TMdaifEqualizer& aEq, const TSplitEq& aFit, TUint16* aPcm) {
		iPrevious = aEq;
		memcpy(iHistory, aPcm, sizeof(iHistory));
		aEq.ProcessResidual(aPcm, KWords, aFit.iPass, aFit.iLow, ETrue);
	}

	TBool PrepareTransition(TMdaifEqualizer& aNext, const TSplitEq& aFit, const TUint16* aPcm) {
		memcpy(iHistory, aPcm, sizeof(iHistory));
		aNext.Process(iHistory, KWords);
		return aFit.Invert(iHistory, KWords);
	}

	void CommitTransition(const TMdaifEqualizer& aPrevious, TUint16* aPcm) {
		iPrevious = aPrevious;
		for (TInt i = 0; i < KWords; ++i) {
			TUint16 sample = aPcm[i];
			aPcm[i] = iHistory[i];
			iHistory[i] = sample;
		}
	}

	void Restore(TMdaifEqualizer& aEq) {
		aEq = iPrevious;
		aEq.Process(iHistory, KWords);
	}
private:
	TMdaifEqualizer iPrevious;
	TUint16 iHistory[KWords];
};

#endif
