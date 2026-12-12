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
	EInfoSerialNumberReadResp = 0x01,
	EInfoPpReadReq = 0x02,
	EInfoPpReadResp = 0x03
};

enum TInfoStatus {
	EInfoOk = 0x00,
	EInfoFail = 0x01,
	EInfoNotSupported = 0x03
};

const TUint8 KInfoSbPp = 0x47;
const TInt KInfoPpSize = 8;
const TUint8 KInfoPpAls = 0x01;
const TUint8 KInfoSnImeiPlain = 0x41;

class DPhoneInfoServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	void ReadProductProfile(const TIsiFrame& aRequest);
	void ReadSerialNumber(const TIsiFrame& aRequest);
};

void DPhoneInfoServer::HandleRequest(const TIsiFrame& aRequest) {
	switch (aRequest.iData[EIsiMessage]) {
		case EInfoSerialNumberReadReq:
			ReadSerialNumber(aRequest);
			return;
		case EInfoPpReadReq:
			ReadProductProfile(aRequest);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

void DPhoneInfoServer::ReadProductProfile(const TIsiFrame& aRequest) {
	TBuf8<2 + KInfoPpSize> reply;
	const TUint8* data = aRequest.iData + EIsiData;
	if (aRequest.iLength != KIsiHeaderSize + reply.MaxLength() || data[0] != 0 || data[1] != 1 ||
		data[2] != KInfoSbPp || data[3] != KInfoPpSize || data[5] != 1 || data[6] != KInfoPpAls) {
		reply.Append(EInfoNotSupported);
		reply.Append(0);
	} else {
		reply.FillZ(reply.MaxLength());
		reply[0] = EInfoOk;
		reply[1] = 1;
		reply[2] = KInfoSbPp;
		reply[3] = KInfoPpSize;
		reply[5] = 1;
		reply[6] = KInfoPpAls;
	}
	IsiRouter::Reply(aRequest, EInfoPpReadResp, reply);
}

void DPhoneInfoServer::ReadSerialNumber(const TIsiFrame& aRequest) {
	TBuf8<2 + KImeiPlainSubBlockSize> reply;
	reply.SetLength(2);
	reply.FillZ();
	if (aRequest.iLength == KIsiHeaderSize || aRequest.iData[EIsiData] != KInfoSnImeiPlain) {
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
