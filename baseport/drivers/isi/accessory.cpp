#include <pmic.h>
#include "isi.h"

const TUint8 KResourceAccessory = 0x1C;

enum TAccessoryMessage {
	EAccessoryStateReq = 0x2D,
	EAccessoryStateResp = 0x2E,
	EAccessoryStateInd = 0x2F,
	EVibraReq = 0x67,
	EVibraResp = 0x68
};

enum TVibraOperation {
	EVibraSetIntensity = 1,
	EVibraStart = 3,
	EVibraStop = 4
};

const TUint8 KAccessoryNone = 0xFF;
const TInt KStateRespSize = 6;

class DAccessoryServer : public DBase, public MIsiServer {
public:
	DAccessoryServer() : iChanged(AccessoryChanged, this, IsiRouter::DfcQ(), 1) {
		iState.FillZ(KStateRespSize);
		iState[0] = KAccessoryNone;
		iState[1] = KAccessoryNone;
	}
	TDfc iChanged;
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	static void AccessoryChanged(TAny* aServer);
	TBuf8<KStateRespSize> iState;
};

void DAccessoryServer::AccessoryChanged(TAny* aServer) {
	DAccessoryServer& self = *static_cast<DAccessoryServer*>(aServer);
	TWiredAccessory accessory = PhyWas::State().iAccessory;
	MdaifAccessoryChanged(accessory);
	TBool headset = accessory == EWiredMono || accessory == EWiredStereo || accessory == EWiredMusic;
	TUint8 type = headset ? 1 : KAccessoryNone;
	if (self.iState[0] == type)
		return;
	self.iState[0] = type;
	self.iState[1] = type;
	IsiRouter::Indicate(KResourceAccessory, EAccessoryStateInd, self.iState);
}

TBool AccessoryAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceAccessory && aMessage == EVibraReq)
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Control vibrator"));
	return ETrue;
}

void DAccessoryServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiMessage] == EVibraReq) {
		const TUint8* request = aRequest.iData + EIsiData;
		TInt r = KErrArgument;
		if (aRequest.iLength == KIsiHeaderSize + 6 && request[0] == 0x40) {
			switch (request[2]) {
				case EVibraSetIntensity:
				case EVibraStart:
					r = Pmic::SetVibra(Abs(TInt(TInt8(request[1]))));
					break;
				case EVibraStop:
					r = Pmic::SetVibra(0);
					break;
			}
		}
		TBuf8<2> response;
		response.FillZ(2);
		response[0] = r == KErrNone ? 0 : 1;
		IsiRouter::Reply(aRequest, EVibraResp, response);
		return;
	}
	if (aRequest.iData[EIsiMessage] != EAccessoryStateReq) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	IsiRouter::Reply(aRequest, EAccessoryStateResp, iState);
}

TInt AccessoryStart() {
	DAccessoryServer* server = new DAccessoryServer;
	if (server == NULL)
		return KErrNoMemory;
	TInt r = PhyWas::Subscribe(server->iChanged);
	if (r != KErrNone) {
		delete server;
		return r;
	}
	IsiRouter::Register(KResourceAccessory, server);
	return KErrNone;
}
