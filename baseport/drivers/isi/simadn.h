#ifndef __SIMADN_H__
#define __SIMADN_H__

#include "simcard.h"
#include "simalpha.h"

const TInt KAdnFooterSize = 14;
const TInt KAdnMaxName = 255 - KAdnFooterSize;
const TInt KAdnMaxNumber = 100;
const TInt KAdnDigits = 20;
const TInt KExtDigits = 20;

struct TSimContactLimits {
	TInt Read(TSimCard& aCard, TSimFile aFile);
	TInt iCount;
	TInt iNameLength;
	TInt iDigits;
};

class TSimContact : public TSimAlpha {
public:
	TInt Read(TSimCard& aCard, TSimFile aFile, TInt aIndex);
	TInt EncodeAdn(TSimFile aBook, TDes8& aRecord, TDes8& aExtra) const;
	TUint16 iNumber[KAdnMaxNumber];
	TInt iNumberLength;
private:
	TInt AppendDigits(const TDesC8& aDigits, TBool aAdn);
};

enum TSimAdnOperation {
	EAdnCreate,
	EAdnReplace,
	EAdnDelete,
	EAdnClear
};

class TSimAdnUpdate {
public:
	TInt Start(TSimCard& aCard, TSimFile aBook, TInt aIndex, TSimAdnOperation aOperation, const TSimContact& aContact);
	TInt Continue(TSimCard& aCard, TInt aIndex);
	TBool IsPending() const { return iIndex != 0; }
	void Reset();
private:
	TInt Commit(TSimCard& aCard, TInt aIndex);
	TBuf8<255> iRecord;
	TBuf8<(KAdnMaxNumber - KAdnDigits + 1) / 2> iExtra;
	TSimFile iBook;
	TSimFile iFile;
	TInt iIndex;
	TInt iCount;
	TUint8 iNext[255];
	TUint8 iState[255];
};

#endif
