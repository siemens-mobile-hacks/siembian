#include <systempower.h>
#include "isi.h"

const TUint8 KResourceMtc = 0x15;

enum TMtcMessage {
	EMtcStateReq = 0x01,
	EMtcStateQueryReq = 0x02,
	EMtcPowerOffReq = 0x03,
	EMtcShutdownSyncReq = 0x12,
	EMtcStateResp = 0x64,
	EMtcStateQueryResp = 0x65,
	EMtcPowerOffResp = 0x66,
	EMtcShutdownSyncResp = 0x75,
	EMtcStateInfoInd = 0xC0
};

enum TMtcState {
	EMtcPowerOff = 0x00,
	EMtcNormal = 0x01,
	EMtcRfInactive = 0x0A
};

enum TMtcCause {
	EMtcNotAllowed = 0x02,
	EMtcNotSupported = 0x14
};

const TUint8 KMtcReady = 0x04;

class DMtcServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	TUint iPowerOffSession;
};

static TMtcState TheMtcState = EMtcNormal;

TBool MtcAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceMtc && (aMessage == EMtcPowerOffReq || aMessage == EMtcShutdownSyncReq))
		return Kern::CurrentThreadHasCapability(ECapabilityPowerMgmt, __PLATSEC_DIAGNOSTIC_STRING("Power off"));
	return ETrue;
}

TBool MtcIsRfActive() {
	return TheMtcState == EMtcNormal;
}

static void CommitState(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiMessage] == EMtcShutdownSyncReq)
		TheMtcState = EMtcPowerOff;
	else
		TheMtcState = static_cast<TMtcState>(aRequest.iData[EIsiData]);
	SystemPower::SetPowerOffPending(TheMtcState == EMtcPowerOff);
}

void DMtcServer::HandleRequest(const TIsiFrame& aRequest) {
	TUint8 message = aRequest.iData[EIsiMessage];
	if ((message == EMtcStateReq || message == EMtcPowerOffReq || message == EMtcShutdownSyncReq) &&
		aRequest.iLength != KIsiHeaderSize + 2) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}

	TBuf8<2> data;
	data.SetLength(data.MaxLength());
	data.FillZ();
	switch (message) {
		case EMtcStateReq: {
			TUint8 target = aRequest.iData[EIsiData];
			if (target != EMtcNormal && target != EMtcRfInactive) {
				data[0] = EMtcNotSupported;
				IsiRouter::Reply(aRequest, EMtcStateResp, data);
				return;
			}
			if (!IsiRouter::Reply(aRequest, EMtcStateResp, data, CommitState))
				return;
			break;
		}
		case EMtcPowerOffReq:
			if (IsiRouter::Reply(aRequest, EMtcPowerOffResp, data))
				iPowerOffSession = aRequest.iSenderSession;
			return;
		case EMtcShutdownSyncReq:
			if (iPowerOffSession != aRequest.iSenderSession) {
				data[0] = EMtcNotAllowed;
				IsiRouter::Reply(aRequest, EMtcShutdownSyncResp, data);
				return;
			}
			if (!IsiRouter::Reply(aRequest, EMtcShutdownSyncResp, data, CommitState))
				return;
			break;
		case EMtcStateQueryReq:
			data[0] = TheMtcState;
			data[1] = TheMtcState;
			IsiRouter::Reply(aRequest, EMtcStateQueryResp, data);
			return;
		default:
			IsiRouter::NotIdentified(aRequest);
			return;
	}

	iPowerOffSession = 0;
	data[0] = TheMtcState;
	data[1] = KMtcReady;
	IsiRouter::Indicate(KResourceMtc, EMtcStateInfoInd, data);
}

TInt MtcStart() {
	DMtcServer* server = new DMtcServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceMtc, server);
	return KErrNone;
}
