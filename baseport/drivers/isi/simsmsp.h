#ifndef __SIMSMSP_H__
#define __SIMSMSP_H__

#include "simcard.h"
#include "simalpha.h"

enum TSimSmsParameter {
	ESmspDestination = 1,
	ESmspCentre = 2,
	ESmspProtocol = 4,
	ESmspCoding = 8,
	ESmspValidity = 16
};

class TSimSmsParameters : public TSimAlpha {
public:
	static TInt Select(TSimCard& aCard);
	TInt Read(TSimCard& aCard, TInt aIndex);
	TInt Write(TSimCard& aCard, TInt aIndex) const;
	TUint8 iAbsent;
	TUint8 iProtocol;
	TUint8 iCoding;
	TUint8 iValidity;
	TBuf8<12> iDestination;
	TBuf8<12> iCentre;
};

#endif
