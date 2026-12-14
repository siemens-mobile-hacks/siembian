#ifndef __MDAIF_TEST_H__
#define __MDAIF_TEST_H__

#include <e32std.h>

class RMdaifTest : public RBusLogicalChannel {
public:
	using RBusLogicalChannel::DoControl;
	using RBusLogicalChannel::DoRequest;

	TInt Open(TInt aMajor = 1) {
		_LIT(KName, "MdaifDriver");
		return DoCreate(KName, TVersion(aMajor, 0, 1), KNullUnit, NULL, NULL, EOwnerProcess);
	}
};

struct TMap {
	TUint32 iAddress;
	TUint32 iSize;
	TUint8** iResult;
	TUint32 iWritable;
};

#endif
