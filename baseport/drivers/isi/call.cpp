#include "isi.h"
#include "emergency.h"

const TUint8 KResourceCall = 0x01;
const TUint8 KDestinationAddress = 0x03;
const TUint8 KCause = 0x08;
const TUint8 KPropertyInfo = 0x13;
const TUint8 KNoCall = 0;
const TUint8 KCauseTypeServer = 2;
const TUint8 KCauseNoCoverage = 0x0F;

enum TCallMessage {
	ECallCreateReq = 0x01,
	ECallCreateResp = 0x02,
	ECallPropertySetReq = 0x21,
	ECallPropertySetResp = 0x22,
	ECallEmergencyNumberCheckReq = 0x28,
	ECallEmergencyNumberCheckResp = 0x29
};

class DCallServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);

private:
	void RejectCall(const TIsiFrame& aRequest);
	void SetProperty(const TIsiFrame& aRequest);
	void CheckEmergencyNumber(const TIsiFrame& aRequest);
};

void DCallServer::HandleRequest(const TIsiFrame& aRequest) {
	switch (aRequest.iData[EIsiMessage]) {
		case ECallCreateReq:
			RejectCall(aRequest);
			break;
		case ECallPropertySetReq:
			SetProperty(aRequest);
			break;
		case ECallEmergencyNumberCheckReq:
			CheckEmergencyNumber(aRequest);
			break;
		default:
			IsiRouter::NotIdentified(aRequest);
	}
}

void DCallServer::RejectCall(const TIsiFrame& aRequest) {
	const TUint8 KReply[] = { KNoCall, 1, KCause, 4, KCauseTypeServer, KCauseNoCoverage };
	IsiRouter::Reply(aRequest, ECallCreateResp, TPtrC8(KReply, sizeof(KReply)));
}

// S60 sets the properties before each call. If they are refused, it does not tell the user that the call failed.
// No call is possible, so there is nothing to keep.
void DCallServer::SetProperty(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (aRequest.iLength < KIsiHeaderSize + 6 || data[2] != KPropertyInfo) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	const TUint8 reply[] = { data[0], 1, KPropertyInfo, 4, data[4], 0 };
	IsiRouter::Reply(aRequest, ECallPropertySetResp, TPtrC8(reply, sizeof(reply)));
}

void DCallServer::CheckEmergencyNumber(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	if (length < 8 || data[1] != 1 || data[2] != KDestinationAddress || data[3] != length - 2 ||
		data[3] != ((6 + 2 * data[7] + 3) & ~3)) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}

	_LIT8(KAlways, "\x11\xf2\xff\x19\xf1\xff");
	_LIT8(KWithoutSim, "\x00\xf0\xff\x80\xff\xff\x11\xf0\xff\x99\xf9\xff\x11\xf8\xff\x11\xf9\xff");
	TPtrC8 address(data + 8, 2 * data[7]);
	TInt digits = MatchEmergencyNumbers(address, KAlways);
	const TDesC8& extra = SimIsPresent() ? SimEmergencyNumbers() : KWithoutSim();
	digits = Max(digits, MatchEmergencyNumbers(address, extra));

	TBuf8<22> reply;
	if (digits) {
		TInt size = (6 + 2 * digits + 3) & ~3;
		reply.FillZ(2 + size);
		reply[0] = 1;
		reply[1] = 1;
		reply[2] = KDestinationAddress;
		reply[3] = size;
		reply[7] = digits;
		memcpy(&reply[8], address.Ptr() + address.Length() - 2 * digits, 2 * digits);
	} else {
		reply.FillZ(2);
	}
	IsiRouter::Reply(aRequest, ECallEmergencyNumberCheckResp, reply);
}

TInt CallStart() {
	DCallServer* server = new DCallServer;
	if (!server)
		return KErrNoMemory;
	IsiRouter::Register(KResourceCall, server, EIsiTelephonyThread);
	return KErrNone;
}
