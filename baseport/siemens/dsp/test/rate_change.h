#ifndef __PCM_RATE_CHANGE_H__
#define __PCM_RATE_CHANGE_H__

#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>

class TPcmRateChange {
public:
	TPcmRateChange() : iRetries(0) {
	}

	TInt Reopen(TInt aRate, TDfc& aReady) {
		TInt r = Pmb8876Dsp::CheckPlaybackProcessed(1);
		if (r == KErrInUse) {
			if (iRetries == 3)
				return KErrTimedOut;
			++iRetries;
			r = iTimer.OneShot(1, aReady);
			return r == KErrNone ? KRequestPending : r;
		}
		iRetries = 0;
		if (r != KErrNone)
			return r;
		r = Pmb8876Dsp::ClosePlayback(1);
		if (r != KErrNone)
			return r;
		return Pmb8876Dsp::OpenPlayback(1, aRate);
	}

	void Cancel() {
		iTimer.Cancel();
		iRetries = 0;
	}

private:
	NTimer iTimer;
	TInt iRetries;
};

#endif
