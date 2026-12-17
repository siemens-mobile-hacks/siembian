#ifndef __ISI_SMSCB_H__
#define __ISI_SMSCB_H__

const TInt KMaxBroadcastSubjects = 40;

enum TSmsCbMode {
	ESmsCbDownload = 0x0C
};

struct TSmsBroadcastSubjects {
	void Decode(const TUint8* aList, TInt aCount) {
		iCount = 0;
		for (TInt i = 0; i < aCount; ++i) {
			TUint16 id = (aList[i] << 8) | aList[aCount + i];
			if (id != 0xFFFF)
				iIds[iCount++] = id;
		}
	}

	TInt iCount;
	TUint16 iIds[KMaxBroadcastSubjects];
};

#endif
