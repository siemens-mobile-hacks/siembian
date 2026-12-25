#include <kernel/kern_priv.h>
#include "d_sim.h"
#include "simcard.h"

class DSimTestDevice : public DLogicalDevice {
public:
	TInt Install() {
		iVersion = TVersion(1, 0, 0);
		return SetName(&KSimTestDevice);
	}
	void GetCaps(TDes8&) const {
	}
	TInt Create(DLogicalChannelBase*& aChannel);
};

class DSimTestChannel : public DLogicalChannelBase {
public:
	~DSimTestChannel() {
		iCard.Close();
	}
	TInt DoCreate(TInt, const TDesC8*, const TVersion&) {
		iCard.iResult = KErrNotReady;
		return KErrNone;
	}
	TInt Request(TInt aFunction, TAny* a1, TAny* a2);
private:
	TInt Open();
	void WriteState(TAny* aState);
	TInt ExecutePin(const TAny* aPin);
	TInt ReadSms(TInt aIndex, TAny* aRecord);
	TInt WriteSms(TInt aIndex, const TAny* aRecord);
	TSimCard iCard;
};

TInt DSimTestDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DSimTestChannel;
	return aChannel ? KErrNone : KErrNoMemory;
}

TInt DSimTestChannel::Open() {
	NKern::ThreadEnterCS();
	iCard.Close();
	TInt r = iCard.Open();
	NKern::ThreadLeaveCS();
	return r;
}

void DSimTestChannel::WriteState(TAny* aState) {
	TSimTestState state;
	state.iPinRequired = iCard.iPinRequired;
	state.iPinAttempts = iCard.iPin1.iAttempts;
	state.iImsi = iCard.iImsi;
	kumemput32(aState, &state, sizeof(state));
}

TInt DSimTestChannel::ExecutePin(const TAny* aPin) {
	TSimTestPin pin;
	kumemget32(&pin, aPin, sizeof(pin));
	NKern::ThreadEnterCS();
	TInt r = iCard.ExecutePinCommand(ESimChv1, static_cast<TSimPinCommand>(pin.iCommand), pin.iCode, pin.iNewCode);
	NKern::ThreadLeaveCS();
	return r;
}

TInt DSimTestChannel::ReadSms(TInt aIndex, TAny* aRecord) {
	TBuf8<KSimTestSmsSize> record;
	NKern::ThreadEnterCS();
	TInt r = iCard.ReadSms(aIndex, record);
	NKern::ThreadLeaveCS();
	Kern::KUDesPut(*static_cast<TDes8*>(aRecord), record);
	return r;
}

TInt DSimTestChannel::WriteSms(TInt aIndex, const TAny* aRecord) {
	TBuf8<KSimTestSmsSize> record;
	Kern::KUDesGet(record, *static_cast<const TDesC8*>(aRecord));
	NKern::ThreadEnterCS();
	TInt r = iCard.UpdateSms(aIndex, record);
	NKern::ThreadLeaveCS();
	return r;
}

TInt DSimTestChannel::Request(TInt aFunction, TAny* a1, TAny* a2) {
	switch (aFunction) {
		case ESimTestOpen:
			return Open();
		case ESimTestState:
			WriteState(a1);
			return KErrNone;
		case ESimTestPin:
			return ExecutePin(a1);
		case ESimTestReadSms:
			return ReadSms(reinterpret_cast<TInt>(a1), a2);
		case ESimTestWriteSms:
			return WriteSms(reinterpret_cast<TInt>(a1), a2);
		default:
			return KErrNotSupported;
	}
}

DECLARE_STANDARD_LDD() {
	return new DSimTestDevice;
}
