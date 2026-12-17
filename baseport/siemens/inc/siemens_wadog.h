#ifndef SIEMENS_WADOG_H
#define SIEMENS_WADOG_H

const TUint32 KPmWadogMinIntervalUs = 450000;
const TUint32 KPmWadogPeriodUs = 2200000;
const TUint32 KPmWadogTerminalPeriodUs = 112500;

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

	TInt IdleLimit(TUint32 aNow, TInt aTickUs) const {
		TUint32 elapsed = aNow - iLastEdge;
		TUint32 period = PeriodUs();
		if (iMode == ERestart || elapsed >= period)
			return 0;
		// Leave the deadline to a real frame IRQ. STM keeps running during light sleep.
		TInt ticks = (period - elapsed) / aTickUs;
		return ticks > 0 ? ticks - 1 : 0;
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
