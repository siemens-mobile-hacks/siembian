#ifndef PMB8876_SIM_ATR_H
#define PMB8876_SIM_ATR_H

const TUint32 KSimAtrStartUs = 1000000;
const TUint32 KSimCardClockKHz = 3250;
const TUint32 KSimAtrFormatUs = (9600u * 372 * 1000 + KSimCardClockKHz - 1) / KSimCardClockKHz;
const TUint32 KSimAtrGapUs = 100000;

class TSimAtrTimer {
public:
	explicit TSimAtrTimer(TUint32 aStart) : iStart(aStart), iReceived(0) {}

	bool Expired(TUint32 aNow, TInt aCount) {
		if (aCount != iReceived) {
			iReceived = aCount;
			iStart = aNow;
		}
		TUint32 elapsed = aNow - iStart;
		if (!aCount)
			return elapsed >= KSimAtrStartUs;
		if (aCount == 1)
			return elapsed >= KSimAtrFormatUs;
		return elapsed >= KSimAtrGapUs;
	}

private:
	TUint32 iStart;
	TInt iReceived;
};

#endif
