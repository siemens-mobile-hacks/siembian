#ifndef PMB8876_GOVERNOR_H
#define PMB8876_GOVERNOR_H

enum TPmb8876CpuLevel {
	ECpu52MHz,
	ECpu104MHz,
	ECpu208MHz
};

const TUint32 KCpuBusyTickUs = 2100;
const TUint32 KCpuBurstUs = 24000;
const TUint32 KCpuWindowUs = 96000;

struct cpu_load {
	TUint32 last_tick_us;
	TUint32 idle_us;

	void record_idle(TUint32 measured_us, TUint32 sleep_us) {
		if (sleep_us) {
			// EL71 A04D7DF4 counts the alignment wait in the corrected frame interval.
			last_tick_us += measured_us - sleep_us;
			idle_us += sleep_us;
		} else {
			idle_us += measured_us;
		}
	}
};

class TCpuGovernor {
public:
	TPmb8876CpuLevel Sample(TPmb8876CpuLevel aLevel, TUint32 aElapsedUs, TUint32 aBusyUs, TPmb8876CpuLevel aPending) {
		// At 52 MHz respond to one busy tick. At 104 MHz allow periodic decoder bursts.
		if (aLevel != ECpu208MHz && aBusyUs >= KCpuBusyTickUs && aBusyUs * 2 >= aElapsedUs)
			iBurstUs += aBusyUs;
		else
			iBurstUs = 0;
		if (iBurstUs && (aLevel == ECpu52MHz || iBurstUs >= KCpuBurstUs)) {
			iBurstUs = 0;
			iElapsedUs = 0;
			iBusyUs = 0;
			return ECpu208MHz;
		}

		// Each window runs at one frequency. Express demand in microseconds at 52 MHz.
		iElapsedUs += aElapsedUs;
		iBusyUs += aBusyUs;
		if (iElapsedUs < KCpuWindowUs)
			return aPending;

		TUint32 work = iBusyUs << aLevel;
		TUint32 elapsed = iElapsedUs;
		iElapsedUs = 0;
		iBusyUs = 0;

		// Hysteresis in 52 MHz units: 1.5 / 1 for the high band and 5/8 / 3/8 for the middle band.
		if (work * 2 >= elapsed * 3 || (aLevel == ECpu208MHz && work >= elapsed))
			return ECpu208MHz;
		if (work * 8 >= elapsed * 5 || (aLevel != ECpu52MHz && work * 8 >= elapsed * 3))
			return ECpu104MHz;
		return ECpu52MHz;
	}

private:
	TUint32 iElapsedUs;
	TUint32 iBusyUs;
	TUint32 iBurstUs;
};

#endif
