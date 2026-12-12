#include <battery.h>
#include <identity.h>
#include <pmb8876_dsp.h>
#include "isi.h"

const TUint8 KResourceSelfTest = 0x35;
const TUint8 KResourceSelfTestEpoc = 0x59;

enum TSelfTestMessage {
	ESelfTestReq = 0x00,
	ESelfTestResp = 0x01,
	ESelfTestStatusReq = 0x02,
	ESelfTestStatusResp = 0x03,
	ESelfTestEpocReq = 0x42,
	ESelfTestEpocResp = 0x43
};

enum TSelfTestResult {
	ESelfTestOk = 0x00,
	ESelfTestFailed = 0x0C
};

class DSelfTestServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
};

void DSelfTestServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iLength != KIsiHeaderSize + 2) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TUint8 resource = aRequest.iData[EIsiResource];
	TUint8 message = aRequest.iData[EIsiMessage];
	TUint8 group = aRequest.iData[EIsiData];
	TUint8 response;
	TInt result;
	if (resource == KResourceSelfTestEpoc && message == ESelfTestEpocReq && group == 0) {
		TBatteryInfo battery;
		Battery::GetState(battery);
		result = battery.iMilliVolts > 0 && battery.iCapacity >= 0 && battery.iCapacity <= 100 ? KErrNone : KErrCorrupt;
		response = ESelfTestEpocResp;
	} else if (resource == KResourceSelfTest && message == ESelfTestStatusReq && group == 1) {
		TPmb8876DspVersion version;
		result = Pmb8876Dsp::GetVersion(version);
		response = ESelfTestStatusResp;
	} else if (resource == KResourceSelfTest && message == ESelfTestStatusReq && group == 4) {
		TBuf8<15> imei;
		result = DeviceIdentity::GetImei(imei);
		response = ESelfTestStatusResp;
	} else if (resource == KResourceSelfTest && message == ESelfTestReq && group == 2) {
		result = Pmb8876Dsp::CheckRuntime();
		response = ESelfTestResp;
	} else {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TBuf8<2> data;
	data.Append(result == KErrNone ? ESelfTestOk : ESelfTestFailed);
	data.Append(0);
	IsiRouter::Reply(aRequest, response, data);
}

TInt SelfTestStart() {
	DSelfTestServer* server = new DSelfTestServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceSelfTest, server);
	IsiRouter::Register(KResourceSelfTestEpoc, server);
	return KErrNone;
}
