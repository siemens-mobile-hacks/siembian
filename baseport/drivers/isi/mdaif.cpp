#include "isi.h"
#include "../s60mdaif/mdaif.h"

const TUint8 KResourceMdaif = 0xF3;

enum TMdaifMessage {
	EMdaifBuffersReq = 0x30,
	EMdaifBuffersResp = 0x31,
	EMdaifStreamReq = 0x32,
	EMdaifStreamResp = 0x33,
	EMdaifWriteReq = 0x34,
	EMdaifWriteResp = 0x35,
	EMdaifOpenReq = 0x3B,
	EMdaifOpenResp = 0x3C,
	EMdaifCloseReq = 0x3D,
	EMdaifCloseResp = 0x3E,
	EMdaifRoutesReq = 0x3F,
	EMdaifRoutesResp = 0x40,
	EMdaifEffectsReq = 0x51,
	EMdaifEffectsResp = 0x52
};

enum TMdaifOperation {
	EMdaifStop = 1,
	EMdaifStart = 2
};

const TUint16 KMdaifRate48000 = 0x0200;
const TInt KMdaifBytesPerMs = 48 * 2 * sizeof(TInt16);

class TMdaifPlayback {
public:
	TMdaifPlayback();
	void Stop();
	TBool Start(const TUint8* aData);
	TBool Write(const TIsiFrame& aRequest);
private:
	static void Complete(TAny* aSelf);
	NTimer iTimer;
	TDfc iDfc;
	TBool iRunning;
	TBool iPending;
	TUint32 iPosition;
	TIsiFrame iRequest;
};

class DMdaifServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	TMdaifPlayback iStreams[KMdaifBufferCount];
};

static TUint16 GetUint16(const TUint8* aData) {
	return (aData[0] << 8) | aData[1];
}

static void PutUint32(TUint8* aData, TUint32 aValue) {
	aData[0] = aValue >> 24;
	aData[1] = aValue >> 16;
	aData[2] = aValue >> 8;
	aData[3] = aValue;
}

TMdaifPlayback::TMdaifPlayback() : iDfc(Complete, this, IsiRouter::DfcQ(), 1) {
}

void TMdaifPlayback::Stop() {
	iTimer.Cancel();
	iDfc.Cancel();
	iRunning = EFalse;
	iPending = EFalse;
	iPosition = 0;
}

TBool TMdaifPlayback::Start(const TUint8* aData) {
	if (GetUint16(aData + 4) != 1 || GetUint16(aData + 8) != KMdaifRate48000)
		return EFalse;
	Stop();
	iRunning = ETrue;
	return ETrue;
}

TBool TMdaifPlayback::Write(const TIsiFrame& aRequest) {
	if (!iRunning || iPending)
		return EFalse;
	const TUint8* data = aRequest.iData + EIsiData;
	if (GetUint16(data + 2) || GetUint16(data + 8) != 1 || GetUint16(data + 10) != KMdaifRate48000)
		return EFalse;
	TUint32 position = GetUint16(data + 4);
	if (position >= KMdaifBufferSize || position % (2 * sizeof(TInt16)))
		return EFalse;

	TInt bytes = position + KMdaifBufferSize - iPosition;
	if (position > iPosition)
		bytes -= KMdaifBufferSize;
	TInt ms = (bytes + KMdaifBytesPerMs - 1) / KMdaifBytesPerMs;
	if (iTimer.OneShot(NKern::TimerTicks(ms), iDfc) != KErrNone)
		return EFalse;
	iRequest.iSenderSession = aRequest.iSenderSession;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize + 6);
	iPosition = position;
	iPending = ETrue;
	return ETrue;
}

void TMdaifPlayback::Complete(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	stream.iPending = EFalse;
	TPtrC8 response(stream.iRequest.iData + EIsiData, 6);
	IsiRouter::Reply(stream.iRequest, EMdaifWriteResp, response);
}

static void ReplyBuffers(const TIsiFrame& aRequest) {
	TBuf8<2 + 8 * KMdaifBufferCount> data;
	data.FillZ(data.MaxLength());
	for (TInt i = 0; i < KMdaifBufferCount; ++i) {
		PutUint32(&data[2 + 4 * i], i * KMdaifBufferSize);
		PutUint32(&data[2 + 4 * (KMdaifBufferCount + i)], KMdaifBufferSize);
	}
	IsiRouter::Reply(aRequest, EMdaifBuffersResp, data);
}

void DMdaifServer::HandleRequest(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TBuf8<6> reply;
	switch (aRequest.iData[EIsiMessage]) {
		case EMdaifBuffersReq:
			if (length != 6)
				break;
			ReplyBuffers(aRequest);
			return;
		case EMdaifStreamReq: {
			if (length != 14)
				break;
			TUint16 slot = GetUint16(data);
			if (slot >= KMdaifBufferCount)
				break;
			TUint16 operation = GetUint16(data + 2);
			reply.Append(data, 2);
			reply.Append(0);
			if (operation == EMdaifStop) {
				iStreams[slot].Stop();
				reply.Append(0);
			} else if (operation == EMdaifStart) {
				reply.Append(iStreams[slot].Start(data) ? 0 : 1);
			} else {
				break;
			}
			reply.Append(data + 8, 2);
			IsiRouter::Reply(aRequest, EMdaifStreamResp, reply);
			return;
		}
		case EMdaifWriteReq: {
			if (length != 14)
				break;
			TUint16 slot = GetUint16(data);
			if (slot < KMdaifBufferCount && iStreams[slot].Write(aRequest))
				return;
			break;
		}
		case EMdaifOpenReq:
			if (length < 10 || GetUint16(data + 8) > (length - 10) / 2)
				break;
			reply.FillZ(4);
			reply[0] = data[0];
			reply[1] = data[1];
			IsiRouter::Reply(aRequest, EMdaifOpenResp, reply);
			return;
		case EMdaifCloseReq:
			if (length != 6)
				break;
			reply.FillZ(4);
			reply[0] = data[0];
			reply[1] = data[1];
			IsiRouter::Reply(aRequest, EMdaifCloseResp, reply);
			return;
		case EMdaifRoutesReq: {
			TInt offset = 0;
			while (offset + 2 <= length && GetUint16(data + offset) != 0xFF)
				offset += 6;
			if (offset + 2 > length)
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifRoutesResp, reply);
			return;
		}
		case EMdaifEffectsReq:
			if (length < 6 || GetUint16(data + 4) > (length - 6) / 4)
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifEffectsResp, reply);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt MdaifStart() {
	DMdaifServer* server = new DMdaifServer;
	if (server == NULL)
		return KErrNoMemory;
	IsiRouter::Register(KResourceMdaif, server);
	return KErrNone;
}
