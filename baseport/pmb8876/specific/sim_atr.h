#ifndef PMB8876_SIM_ATR_H
#define PMB8876_SIM_ATR_H

const TUint KSimErrors = SIM_STAT_OVRRUN | SIM_STAT_PARINT;
const TUint32 KSimAtrStartUs = 1000000;
const TUint32 KSimCardClockKHz = 3250;
const TUint32 KSimAtrFormatUs = (9600u * 372 * 1000 + KSimCardClockKHz - 1) / KSimCardClockKHz;
const TUint32 KSimAtrGapUs = 100000;

inline TInt SimAtrLength(const TUint8* aAtr, TInt aCount) {
	if (!aCount)
		return 0;
	if (aAtr[0] != 0x3B)
		return aAtr[0] == 0x3F ? KErrNotSupported : KErrCorrupt;
	if (aCount == 1)
		return 0;
	TUint8 format = aAtr[1];
	TInt offset = 2;
	for (;;) {
		for (TUint mask = 0x10; mask <= 0x40; mask <<= 1) {
			if (format & mask)
				++offset;
		}
		if (!(format & 0x80))
			return offset + (aAtr[1] & 15);
		if (offset >= aCount)
			return 0;
		format = aAtr[offset++];
		if (format & 15)
			return KErrNotSupported;
	}
}

inline TInt SimAtrResult(TInt aWait, TUint aStatus, const TUint8* aAtr, TInt aCount, TInt aCapacity) {
	if (aWait != KErrNone && aWait != KErrTimedOut)
		return aWait;
	if ((aStatus & KSimErrors) || aCount > aCapacity)
		return KErrCorrupt;
	if (aWait == KErrTimedOut)
		return aCount ? KErrTimedOut : KErrNotFound;
	TInt length = SimAtrLength(aAtr, aCount);
	if (length < 0)
		return length;
	if (length != aCount)
		return KErrCorrupt;
	return KErrNone;
}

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
