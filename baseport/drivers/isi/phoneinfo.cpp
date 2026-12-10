#include <identity.h>
#include "isi.h"

// Phone information (PN_PHONE_INFO): the IMEI in plain text, from the identity the phone's maker gave it. Layouts
// as the Nokia modem adaptation's infoisi.h has them.
const TUint8 KResourcePhoneInfo = 0x1B;
const TInt KImeiDigits = 15;
const TInt KImeiPlainSubBlockSize = 20;
const TInt KImeiPlainStringSize = 16;

enum TInfoMessage {
	EInfoSerialNumberReadReq = 0x00,
	EInfoSerialNumberReadResp = 0x01
};

enum TInfoStatus {
	EInfoOk = 0x00,
	EInfoFail = 0x01,
	EInfoNotSupported = 0x03
};

const TUint8 KInfoSnImeiPlain = 0x41;

class DPhoneInfoServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	void ReadSerialNumber(const TIsiFrame& aRequest);
};

void DPhoneInfoServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiMessage] == EInfoSerialNumberReadReq)
		ReadSerialNumber(aRequest);
	else
		IsiRouter::NotIdentified(aRequest);
}

void DPhoneInfoServer::ReadSerialNumber(const TIsiFrame& aRequest) {
	TBuf8<2 + KImeiPlainSubBlockSize> reply;
	reply.SetLength(2);
	reply.FillZ();
	if (aRequest.iData[EIsiData] != KInfoSnImeiPlain) {
		reply[0] = EInfoNotSupported;
		IsiRouter::Reply(aRequest, EInfoSerialNumberReadResp, reply);
		return;
	}
	TBuf8<KImeiDigits> imei;
	if (DeviceIdentity::GetImei(imei) != KErrNone) {
		reply[0] = EInfoFail;
		IsiRouter::Reply(aRequest, EInfoSerialNumberReadResp, reply);
		return;
	}
	reply[0] = EInfoOk;
	reply[1] = 1;
	reply.Append(KInfoSnImeiPlain);
	reply.Append(KImeiPlainSubBlockSize);
	reply.Append(0);
	reply.Append(KImeiPlainStringSize);
	reply.Append(imei);
	while (reply.Length() < reply.MaxLength())
		reply.Append(0);
	IsiRouter::Reply(aRequest, EInfoSerialNumberReadResp, reply);
}

TInt PhoneInfoStart() {
	DPhoneInfoServer* server = new DPhoneInfoServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourcePhoneInfo, server);
	return KErrNone;
}
