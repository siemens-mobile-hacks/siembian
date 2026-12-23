#ifndef __PCM_RATE_CHANGE_H__
#define __PCM_RATE_CHANGE_H__

#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>

class TPcmRateChange {
public:
	TPcmRateChange() : iRetries(0) {
	}

	TInt Reopen(TInt aRate, TDfc& aReady) {
		TInt r = Pmb8876Dsp::ChangeSecondaryRate(aRate);
		if (r == KErrInUse && iRetries < 3) {
			++iRetries;
			r = iTimer.OneShot(1, aReady);
			return r == KErrNone ? KRequestPending : r;
		}
		iRetries = 0;
		if (r == KRequestPending)
			Pmb8876Dsp::NotifyPlayback(1, &aReady);
		return r == KErrInUse ? KErrTimedOut : r;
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
