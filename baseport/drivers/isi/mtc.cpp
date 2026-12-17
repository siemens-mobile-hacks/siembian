#include <systempower.h>
#include "isi.h"

const TUint8 KResourceMtc = 0x15;

enum TMtcMessage {
	EMtcStateReq = 0x01,
	EMtcStateQueryReq = 0x02,
	EMtcPowerOffReq = 0x03,
	EMtcPowerOnReq = 0x04,
	EMtcStartupSyncReq = 0x0B,
	EMtcShutdownSyncReq = 0x12,
	EMtcStateResp = 0x64,
	EMtcStateQueryResp = 0x65,
	EMtcPowerOffResp = 0x66,
	EMtcPowerOnResp = 0x67,
	EMtcStartupSyncResp = 0x6E,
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
	virtual void SessionClosed(TUint aSession);
};

static TMtcState RadioState = EMtcNormal;
static TUint32 PowerOffSession;
static TBool ShutdownConfirmed;

static TMtcState MtcState() {
	return ShutdownConfirmed && __e32_atomic_load_acq32(&PowerOffSession) ? EMtcPowerOff : RadioState;
}

TBool MtcAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceMtc && (aMessage == EMtcPowerOffReq || aMessage == EMtcShutdownSyncReq))
		return Kern::CurrentThreadHasCapability(ECapabilityPowerMgmt, __PLATSEC_DIAGNOSTIC_STRING("Power off"));
	return ETrue;
}

TBool MtcIsRfActive() {
	return MtcState() == EMtcNormal;
}

static void CancelShutdown() {
	if (ShutdownConfirmed)
		SystemPower::SetPowerOffPending(EFalse);
	__e32_atomic_store_rel32(&PowerOffSession, 0);
}

void DMtcServer::SessionClosed(TUint aSession) {
	if (PowerOffSession == aSession)
		CancelShutdown();
}

static void CommitState(const TIsiFrame& aRequest) {
	TUint8 message = aRequest.iData[EIsiMessage];
	if (message == EMtcShutdownSyncReq) {
		ShutdownConfirmed = ETrue;
		SystemPower::SetPowerOffPending(ETrue);
		return;
	}

	if (PowerOffSession)
		CancelShutdown();
	ShutdownConfirmed = EFalse;
	if (message == EMtcPowerOffReq)
		__e32_atomic_store_rel32(&PowerOffSession, aRequest.iSenderSession);
	else
		RadioState = static_cast<TMtcState>(aRequest.iData[EIsiData]);
}

void DMtcServer::HandleRequest(const TIsiFrame& aRequest) {
	TUint8 message = aRequest.iData[EIsiMessage];
	if ((message == EMtcStateReq || message == EMtcPowerOffReq || message == EMtcPowerOnReq ||
		message == EMtcStartupSyncReq || message == EMtcShutdownSyncReq) &&
		aRequest.iLength != KIsiHeaderSize + 2) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}

	TBuf8<2> data;
	data.SetLength(data.MaxLength());
	data.FillZ();
	TUint owner = __e32_atomic_load_acq32(&PowerOffSession);
	TBool busy = owner && owner != aRequest.iSenderSession;
	switch (message) {
		case EMtcStateReq: {
			TUint8 target = aRequest.iData[EIsiData];
			if (busy || (target != EMtcNormal && target != EMtcRfInactive)) {
				data[0] = busy ? EMtcNotAllowed : EMtcNotSupported;
				IsiRouter::Reply(aRequest, EMtcStateResp, data);
				return;
			}
			if (!IsiRouter::Reply(aRequest, EMtcStateResp, data, CommitState))
				return;
			break;
		}
		case EMtcPowerOnReq:
		case EMtcStartupSyncReq: {
			TMtcMessage response = message == EMtcPowerOnReq ? EMtcPowerOnResp : EMtcStartupSyncResp;
			if (owner)
				data[0] = EMtcNotAllowed;
			IsiRouter::Reply(aRequest, response, data);
			return;
		}
		case EMtcPowerOffReq:
			if (busy) {
				data[0] = EMtcNotAllowed;
				IsiRouter::Reply(aRequest, EMtcPowerOffResp, data);
				return;
			}
			IsiRouter::Reply(aRequest, EMtcPowerOffResp, data, CommitState);
			return;
		case EMtcShutdownSyncReq:
			if (owner != aRequest.iSenderSession || ShutdownConfirmed) {
				data[0] = EMtcNotAllowed;
				IsiRouter::Reply(aRequest, EMtcShutdownSyncResp, data);
				return;
			}
			if (!IsiRouter::Reply(aRequest, EMtcShutdownSyncResp, data, CommitState))
				return;
			break;
		case EMtcStateQueryReq:
			data[0] = MtcState();
			data[1] = data[0];
			IsiRouter::Reply(aRequest, EMtcStateQueryResp, data);
			return;
		default:
			IsiRouter::NotIdentified(aRequest);
			return;
	}

	data[0] = MtcState();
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
