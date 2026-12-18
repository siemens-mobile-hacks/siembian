#ifndef SIEMENS_WADOG_H
#define SIEMENS_WADOG_H

const TUint32 KPmWadogMinIntervalUs = 450000;
const TUint32 KPmWadogPeriodUs = 2200000;
const TUint32 KPmWadogTerminalPeriodUs = 112500;

const TUint32 KPmWadogFrameUs = 4615;

class TPmWadog {
public:
	enum TMode {
		ERunning,
		ERestart,
		EPowerOffFailed
	};

	TPmWadog() : iLastEdge(0), iMode(ERunning) {
	}

	TBool CanToggle(TUint32 aNow) const {
		return aNow - iLastEdge >= KPmWadogMinIntervalUs;
	}

	TBool Due(TUint32 aNow) const {
		if (iMode == ERestart)
			return CanToggle(aNow);
		return aNow - iLastEdge >= PeriodUs();
	}

	TInt SleepLimit(TUint32 aNow, TUint32& aElapsedUs) const {
		if (iMode != ERunning)
			return 0;
		aElapsedUs = aNow - iLastEdge;
		if (aElapsedUs >= KPmWadogPeriodUs)
			return 0;
		return (KPmWadogPeriodUs - aElapsedUs) / KPmWadogFrameUs;
	}

	void CorrectSleep(TUint32 aNow, TUint32 aElapsedUs, TInt aFrames) {
		iLastEdge = aNow - aElapsedUs - aFrames * KPmWadogFrameUs;
	}

private:
	TUint32 PeriodUs() const {
		// EL71 v45 deliberately violates the minimum interval if PASIC fails to power off.
		return iMode == EPowerOffFailed ? KPmWadogTerminalPeriodUs : KPmWadogPeriodUs;
	}

public:
	TUint32 iLastEdge;
	TMode iMode;
};

#endif
