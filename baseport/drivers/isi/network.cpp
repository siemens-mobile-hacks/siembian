#include "isi.h"

const TUint8 KResourceNetwork = 0x0A;
const TUint8 KResourceGpds = 0x31;

enum TNetworkMessage {
	ENetRegStatusGetReq = 0x00,
	ENetRegStatusGetResp = 0x01,
	ENetRatReq = 0x36,
	ENetRatResp = 0x37
};

enum TGpdsMessage {
	EGpdsStatusReq = 0x19,
	EGpdsStatusResp = 0x1A,
	EGpdsConfigurationInfoReq = 0x30,
	EGpdsConfigurationInfoResp = 0x31
};

enum TNetSubBlock {
	ENetRegInfoCommon = 0x00,
	ENetGsmRegInfo = 0x09,
	ENetRatInfo = 0x2C
};

enum TNetRegStatus {
	ENetNoServiceNotSearching = 0x05,
	ENetNoServiceNoSim = 0x06,
	ENetPowerOff = 0x08
};

enum TNetRatType {
	ENetCurrentRat = 0x00,
	ENetSupportedRats = 0x01
};

const TUint8 KNetCauseOk = 0;
const TUint8 KNetSelectAutomatic = 2;
const TUint8 KNetGsmRat = 1;
const TInt KRegInfoSize = 8;
const TInt KGsmRegInfoSize = 24;
const TInt KRatInfoSize = 8;
const TUint8 KGpdsDetached = 0x00;
const TUint8 KGpdsTransferNotAvailable = 0x00;
const TUint8 KGpdsTransferCauseDetached = 0x03;
const TUint8 KGpdsAttachManual = 0x00;
const TUint8 KGpdsMtActivationReject = 0x00;
const TUint8 KGpdsClassCGsm = 0x01;
const TUint8 KGpdsAlwaysOnInactive = 0x00;

class DNetworkServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
};

void DNetworkServer::HandleRequest(const TIsiFrame& aRequest) {
	TUint8 resource = aRequest.iData[EIsiResource];
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt length = aRequest.iLength - KIsiHeaderSize;
	if (resource == KResourceNetwork && message == ENetRegStatusGetReq && !length) {
		TBuf8<2 + KRegInfoSize + KGsmRegInfoSize> data;
		data.FillZ(data.MaxLength());
		data[0] = KNetCauseOk;
		data[1] = 2;
		data[2] = ENetRegInfoCommon;
		data[3] = KRegInfoSize;
		TNetRegStatus status = SimIsPresent() ? ENetNoServiceNotSearching : ENetNoServiceNoSim;
		data[4] = MtcIsRfActive() ? status : ENetPowerOff;
		data[5] = KNetSelectAutomatic;
		data[2 + KRegInfoSize] = ENetGsmRegInfo;
		data[3 + KRegInfoSize] = KGsmRegInfoSize;
		IsiRouter::Reply(aRequest, ENetRegStatusGetResp, data);
		return;
	}
	if (resource == KResourceNetwork && message == ENetRatReq && length == 1) {
		TUint8 type = aRequest.iData[EIsiData];
		if (type != ENetCurrentRat && type != ENetSupportedRats) {
			IsiRouter::NotIdentified(aRequest);
			return;
		}
		TBuf8<2 + KRatInfoSize> data;
		data.FillZ(data.MaxLength());
		data[0] = KNetCauseOk;
		data[1] = 1;
		data[2] = ENetRatInfo;
		data[3] = KRatInfoSize;
		data[4] = KNetGsmRat;
		data[5] = 1;
		IsiRouter::Reply(aRequest, ENetRatResp, data);
		return;
	}
	if (resource != KResourceGpds || length) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TBuf8<12> data;
	if (message == EGpdsStatusReq) {
		data.FillZ(10);
		data[0] = KGpdsDetached;
		data.Append(KGpdsTransferNotAvailable);
		data.Append(KGpdsTransferCauseDetached);
		IsiRouter::Reply(aRequest, EGpdsStatusResp, data);
		return;
	}
	if (message == EGpdsConfigurationInfoReq) {
		data.Append(KGpdsAttachManual);
		data.Append(KGpdsMtActivationReject);
		data.Append(KGpdsClassCGsm);
		data.Append(KGpdsAlwaysOnInactive);
		data.Append(0);
		data.Append(0);
		IsiRouter::Reply(aRequest, EGpdsConfigurationInfoResp, data);
		return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt NetworkStart() {
	DNetworkServer* server = new DNetworkServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceNetwork, server, EIsiTelephonyThread);
	IsiRouter::Register(KResourceGpds, server, EIsiTelephonyThread);
	return KErrNone;
}
