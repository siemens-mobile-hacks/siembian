#include <realtimeclock.h>
#include "isi.h"

const TUint8 KResourceTime = 0x19;
const TUint8 KTimeOk = 1;
const TUint8 KTimeRtcState = 4;

enum TTimeMessage {
	ETimeReadReq = 0x0A,
	ETimeReadResp = 0x0B
};

enum TRtcState {
	ERtcTimeSet = 1,
	ERtcTimeNotSet = 2
};

class DTimeServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
};

void DTimeServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiMessage] != ETimeReadReq || aRequest.iLength != KIsiHeaderSize + 2) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}

	TBuf8<6> data;
	data.Append(KTimeOk);
	data.Append(1);
	data.Append(KTimeRtcState);
	data.Append(4);
	data.Append(RealTimeClock::IsTimeSet() ? ERtcTimeSet : ERtcTimeNotSet);
	data.Append(0);
	IsiRouter::Reply(aRequest, ETimeReadResp, data);
}

TInt TimeStart() {
	DTimeServer* server = new DTimeServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceTime, server);
	return KErrNone;
}
