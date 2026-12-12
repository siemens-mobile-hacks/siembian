#include <pmic.h>
#include "isi.h"

// Accessories (resource 0x1C) as the N73 core ROM's DOS plugin asks for them (CLDSYAccessoryMapper): the state query
// 0x2D is answered by 0x2E with the accessory type and sub-type (FF for none), three filler bytes and a sub-block
// count, which DosServer reads in full. The board has no accessory detection yet, so the answer is always "none" and
// indications 0x2F (changed) and 0x32 (keys) are never sent.
const TUint8 KResourceAccessory = 0x1C;

enum TAccessoryMessage {
	EAccessoryStateReq = 0x2D,
	EAccessoryStateResp = 0x2E,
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
	virtual void HandleRequest(const TIsiFrame& aRequest);
};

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
	TBuf8<KStateRespSize> data;
	data.SetLength(data.MaxLength());
	data.FillZ();
	data[0] = KAccessoryNone;
	data[1] = KAccessoryNone;
	IsiRouter::Reply(aRequest, EAccessoryStateResp, data);
}

TInt AccessoryStart() {
	DAccessoryServer* server = new DAccessoryServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceAccessory, server);
	return KErrNone;
}
