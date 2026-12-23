#ifndef SIMBA_DEVSOUND_RESAMPLE_H
#define SIMBA_DEVSOUND_RESAMPLE_H

#include "pcm.h"

namespace Pcm {

#include <devsound-coefficients.inc>

class TResampler {
public:
	void Configure(TInt aStep, TInt aPhases, const TInt16 (*aTable)[KTaps]) {
		iStep = aStep;
		iPhases = aPhases;
		iTable = aTable;
	}

	TInt InputFrames(TInt aFrames) const {
		return (iPhase + aFrames * iStep) / iPhases;
	}

	TInt Mix(TInt64* aOutput, TInt aFrames, const TInt16* aInput, TInt aAvailable, TInt aChannels, TInt aLeft, TInt aRight) {
		TInt consumed = 0;
		for (TInt i = 0; i < aFrames; ++i) {
			iPhase += iStep;
			while (iPhase >= iPhases) {
				iPhase -= iPhases;
				iHead = (iHead + KTaps - 1) % KTaps;
				TInt16 left = 0;
				TInt16 right = 0;
				if (consumed < aAvailable) {
					left = aInput[0];
					right = aInput[aChannels - 1];
					aInput += aChannels;
					++consumed;
				}
				iLeft[iHead] = iLeft[iHead + KTaps] = left;
				iRight[iHead] = iRight[iHead + KTaps] = right;
			}
			const TInt16* taps = iTable[iPhase];
			TInt left = 0;
			TInt right = 0;
			for (TInt j = 0; j < KTaps; ++j) {
				left += iLeft[iHead + j] * taps[j];
				right += iRight[iHead + j] * taps[j];
			}
			aOutput[2 * i] += (TInt64(left) * aLeft) >> 14;
			aOutput[2 * i + 1] += (TInt64(right) * aRight) >> 14;
		}
		return consumed;
	}
private:
	const TInt16 (*iTable)[KTaps];
	TInt iStep;
	TInt iPhases;
	TInt iPhase;
	TInt iHead;
	TInt16 iLeft[KTaps * 2];
	TInt16 iRight[KTaps * 2];
};

}

#endif
