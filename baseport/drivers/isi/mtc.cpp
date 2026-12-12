#include "isi.h"

// The modem's state (PN_MTC): it runs normally, or with its radio off when the user side asks; message layouts as
// oFono's isimodem driver has them (mtc.h)
const TUint8 KResourceMtc = 0x15;

enum TMtcMessage {
	EMtcStateReq = 0x01,
	EMtcStateQueryReq = 0x02,
	EMtcStateResp = 0x64,
	EMtcStateQueryResp = 0x65,
	EMtcStateInfoInd = 0xC0
};

enum TMtcState {
	EMtcNormal = 0x01,
	EMtcRfInactive = 0x0A
};

enum TMtcCause {
	EMtcOk = 0x00,
	EMtcNotSupported = 0x14
};

const TUint8 KMtcReady = 0x04;

class DMtcServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
};

static TMtcState TheMtcState = EMtcNormal;

TBool MtcIsRfActive() {
	return TheMtcState == EMtcNormal;
}

void DMtcServer::HandleRequest(const TIsiFrame& aRequest) {
	TBuf8<2> data;
	data.SetLength(data.MaxLength());
	data.FillZ();
	switch (aRequest.iData[EIsiMessage]) {
		case EMtcStateReq: {
			if (aRequest.iLength != KIsiHeaderSize + 2) {
				IsiRouter::NotIdentified(aRequest);
				return;
			}
			TUint8 target = aRequest.iData[EIsiData];
			TBool known = target == EMtcNormal || target == EMtcRfInactive;
			data[0] = known ? EMtcOk : EMtcNotSupported;
			IsiRouter::Reply(aRequest, EMtcStateResp, data);
			if (!known)
				return;
			TheMtcState = static_cast<TMtcState>(target);
			data[0] = TheMtcState;
			data[1] = KMtcReady;
			IsiRouter::Indicate(KResourceMtc, EMtcStateInfoInd, data);
			return;
		}
		case EMtcStateQueryReq:
			data[0] = TheMtcState;
			data[1] = TheMtcState;
			IsiRouter::Reply(aRequest, EMtcStateQueryResp, data);
			return;
		default:
			IsiRouter::NotIdentified(aRequest);
	}
}

TInt MtcStart() {
	DMtcServer* server = new DMtcServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceMtc, server);
	return KErrNone;
}
