#ifndef PMB8876_SIM_ATR_H
#define PMB8876_SIM_ATR_H

const TUint KSimErrors = SIM_STAT_OVRRUN | SIM_STAT_PARINT;
const TInt KSimAtrStartMs = 1000;
const TInt KSimCardClockKHz = 3250;
const TInt KSimAtrFormatMs = (9600 * 372 + KSimCardClockKHz - 1) / KSimCardClockKHz;
const TInt KSimAtrGapMs = 100;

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

// The longest wait for the next character after aCount received ones
inline TInt SimAtrTimeoutMs(TInt aCount) {
	if (!aCount)
		return KSimAtrStartMs;
	return aCount == 1 ? KSimAtrFormatMs : KSimAtrGapMs;
}

#endif
