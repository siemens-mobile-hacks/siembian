#ifndef __D_SIM_H__
#define __D_SIM_H__

#include <e32cmn.h>

_LIT(KSimTestDevice, "SimTest");

enum TSimTestControl {
	ESimTestOpen,
	ESimTestState,
	ESimTestPin,
	ESimTestReadSms,
	ESimTestWriteSms
};

struct TSimTestState {
	TBool iPinRequired;
	TInt iPinAttempts;
	TBuf8<9> iImsi;
};

struct TSimTestPin {
	TInt iCommand;
	TBuf8<8> iCode;
	TBuf8<8> iNewCode;
};

const TInt KSimTestSmsSize = 176;

#ifndef __KERNEL_MODE__
#include <e32std.h>

// The channel owns its own card object, so it replaces the SIM server of the phone while the card is free.
class RSimTest : public RBusLogicalChannel {
public:
	TInt Open() {
		return DoCreate(KSimTestDevice, TVersion(1, 0, 0), KNullUnit, NULL, NULL, EOwnerThread);
	}
	TInt OpenCard() {
		return DoControl(ESimTestOpen);
	}
	TSimTestState State() {
		TSimTestState state;
		DoControl(ESimTestState, &state);
		return state;
	}
	TInt ExecutePin(TInt aCommand, const TDesC8& aCode, const TDesC8& aNewCode = KNullDesC8) {
		TSimTestPin pin;
		pin.iCommand = aCommand;
		pin.iCode = aCode;
		pin.iNewCode = aNewCode;
		return DoControl(ESimTestPin, &pin);
	}
	TInt ReadSms(TInt aIndex, TDes8& aRecord) {
		return DoControl(ESimTestReadSms, reinterpret_cast<TAny*>(aIndex), &aRecord);
	}
	TInt WriteSms(TInt aIndex, const TDesC8& aRecord) {
		return DoControl(ESimTestWriteSms, reinterpret_cast<TAny*>(aIndex), const_cast<TDesC8*>(&aRecord));
	}
};
#endif

#endif
