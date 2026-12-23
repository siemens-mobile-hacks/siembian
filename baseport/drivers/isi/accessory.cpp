#include <pmic.h>
#include "isi.h"

const TUint8 KResourceAccessory = 0x1C;

enum TAccessoryMessage {
	EAccessoryStateReq = 0x2D,
	EAccessoryStateResp = 0x2E,
	EAccessoryStateInd = 0x2F,
	EAccessoryControlInd = 0x32,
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
	void Update(const TPhyWasState& aState, TBool aResync);
	TPhyWasState iWired;
	TBool iPressed;
	TBuf8<KStateRespSize> iState;
};

void DAccessoryServer::AccessoryChanged(TAny* aServer) {
	DAccessoryServer& self = *static_cast<DAccessoryServer*>(aServer);
	TPhyWasEvent state;
	for (;;) {
		TInt r = PhyWas::NextChange(self.iChanged, state);
		if (r != KErrNone && r != KErrOverflow)
			return;
		self.Update(state, r == KErrOverflow);
	}
}

void DAccessoryServer::Update(const TPhyWasState& aState, TBool aResync) {
	TPhyWasState previous = iWired;
	iWired = aState;
	if (!aResync && aState.iAccessory == previous.iAccessory) {
		if (previous.iButtonDown == aState.iButtonDown)
			return;
		if (iPressed && !aState.iButtonDown) {
			_LIT8(KPausePlay, "\x00\x01\x01\x08\x00\x01\x00\x00\x00\x00");
			IsiRouter::Indicate(KResourceAccessory, EAccessoryControlInd, KPausePlay);
		}
		iPressed = aState.iButtonDown;
		return;
	}
	iPressed = EFalse;
	TWiredAccessory accessory = aState.iAccessory;
	AudioAccessoryChanged(accessory);
	TBool headset = accessory == EWiredMono || accessory == EWiredStereo || accessory == EWiredMusic;
	TUint8 type = headset ? 1 : KAccessoryNone;
	if (iState[0] == type)
		return;
	iState[0] = type;
	iState[1] = type;
	IsiRouter::Indicate(KResourceAccessory, EAccessoryStateInd, iState);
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
