#include "isi.h"

const TUint8 KResourceSim = 0x09;
const TUint8 KResourceSecurity = 0x08;

enum TSimMessage {
	ESimReadImsiReq = 0x1D,
	ESimReadImsiResp = 0x1E,
	ESimReadFlagsReq = 0x2B,
	ESimReadFlagsResp = 0x2C,
	ESimReadIndicatorsReq = 0x2D,
	ESimReadIndicatorsResp = 0x2E,
	ESimReadTableReq = 0x31,
	ESimReadTableResp = 0x32,
	ESimCompareImsiReq = 0x3B,
	ESimCompareImsiResp = 0x3C,
	ESimStatusReq = 0xC0,
	ESimStatusResp = 0xC1
};

enum TSimService {
	ESimCardStatus = 0x00,
	ESimPin = 0x01,
	ESimFlags = 0x02,
	ESimIndicators = 0x04,
	ESimImsi = 0x2D,
	ESimServiceTable = 0x3B,
	ESimNoService = 0xFA
};

enum TSecurityMessage {
	ESecStateReq = 0x11,
	ESecStateResp = 0x12
};

const TUint8 KSimDisconnected = 0x06;
const TUint8 KSecStartupOk = 0x05;
const TUint8 KSecStateInactive = 0x13;

struct TSimRequest {
	TSimMessage iRequest;
	TSimService iService;
	TInt iLength;
	TSimMessage iResponse;
};

const TSimRequest KSimRequests[] = {
	{ESimStatusReq, ESimCardStatus, 2, ESimStatusResp},
	{ESimStatusReq, ESimPin, 2, ESimStatusResp},
	{ESimCompareImsiReq, ESimNoService, 2, ESimCompareImsiResp},
	{ESimReadTableReq, ESimServiceTable, 3, ESimReadTableResp},
	{ESimReadFlagsReq, ESimFlags, 2, ESimReadFlagsResp},
	{ESimReadIndicatorsReq, ESimIndicators, 2, ESimReadIndicatorsResp},
	{ESimReadImsiReq, ESimImsi, 2, ESimReadImsiResp}
};
const TInt KSimRequestCount = sizeof(KSimRequests) / sizeof(KSimRequests[0]);

class DSimServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
};

void DSimServer::HandleRequest(const TIsiFrame& aRequest) {
	TUint8 resource = aRequest.iData[EIsiResource];
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TBuf8<2> data;
	if (resource == KResourceSim) {
		for (TInt i = 0; i < KSimRequestCount; ++i) {
			const TSimRequest& entry = KSimRequests[i];
			if (message != entry.iRequest || length != entry.iLength || aRequest.iData[EIsiData] != entry.iService)
				continue;
			data.Append(entry.iService);
			data.Append(KSimDisconnected);
			IsiRouter::Reply(aRequest, entry.iResponse, data);
			return;
		}
	}
	if (resource == KResourceSecurity && message == ESecStateReq && length == 2) {
		data.Append(KSecStartupOk);
		data.Append(KSecStateInactive);
		IsiRouter::Reply(aRequest, ESecStateResp, data);
		return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt SimStart() {
	DSimServer* server = new DSimServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceSim, server);
	IsiRouter::Register(KResourceSecurity, server);
	return KErrNone;
}
