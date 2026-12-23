#include "isi.h"

const TUint8 KResourceAudio = 0x0B;
const TUint8 KClientTypes[] = { 0x01, 0x0A, 0x03 };
const TInt KClientCount = sizeof(KClientTypes) / sizeof(KClientTypes[0]);

enum TAudioMessage {
	EAudioOpenReq = 0x00,
	EAudioOpenResp = 0x01,
	EAudioOpenFail = 0x02,
	EAudioCloseReq = 0x04,
	EAudioCloseResp = 0x05,
	EAudioCloseFail = 0x06,
	EAudioReadReq = 0x11,
	EAudioReadResp = 0x12,
	EAudioReadFail = 0x13,
	EAudioWriteReq = 0x14,
	EAudioWriteResp = 0x15,
	EAudioWriteFail = 0x16,
	EAudioResetReq = 0x19,
	EAudioResetResp = 0x1A,
	EAudioResetFail = 0x1B
};

enum TAudioOperation {
	EAudioSet = 0,
	EAudioOr = 3,
	EAudioAnd = 4
};

enum TAudioSubBlock {
	EParameterValue = 2,
	EParameterWrite = 3
};

struct TAudioParameter {
	TUint8 iDevice;
	TUint8 iParameter;
};

enum TPlaybackParameter {
	EReceiverVolume,
	ESpeakerVolume,
	EOutputEnabled
};

const TAudioParameter KAudioParameters[] = {
	{1, 0x00},
	{4, 0x02},
	{5, 0x08},
	{4, 0x00},
	{4, 0x01},
	{4, 0x05},
	{4, 0x0C},
	{5, 0x00},
	{5, 0x05},
	{5, 0x06},
	{5, 0x0C},
	{5, 0x0D},
	{5, 0x0E},
	{6, 0x01},
	{8, 0x0F}
};
const TInt KParameterCount = sizeof(KAudioParameters) / sizeof(KAudioParameters[0]);
const TInt KReceiverEnabled = KParameterCount;
const TInt KValueCount = KParameterCount + 1;
const TInt KParameterSize = 8;
const TInt KWriteHeaderSize = 6;

struct TAudioSession {
	TUint iSession;
	TBool iOpen[KClientCount];
};

struct TMediaSettings {
	TUint16 iVolume;
	TUint16 iEnabled;
};

class DAudioServer : public DBase, public MIsiServer {
public:
	void SelectRoutes(TDspMediaOutput aOutput, TDspCaptureInput aInput);
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	void ReadParameter(const TIsiFrame& aRequest);
	TBool ApplyParameters(const TUint16* aValues);
	TBool WriteParameters(const TIsiFrame& aRequest, const TAudioSession& aSession);
	TAudioSession iSessions[KIsiMaxEndpoints];
	TUint16 iValues[KValueCount];
	TDspMediaOutput iOutput;
	TMediaSettings iMedia[EDspMediaOutputCount];
};

static DAudioServer* TheAudioServer;

void DAudioServer::SelectRoutes(TDspMediaOutput aOutput, TDspCaptureInput aInput) {
	if (aOutput == iOutput)
		return;
	iMedia[iOutput].iVolume = iValues[ESpeakerVolume];
	iMedia[iOutput].iEnabled = iValues[EOutputEnabled];
	iOutput = aOutput;
	iValues[ESpeakerVolume] = iMedia[iOutput].iVolume;
	iValues[EOutputEnabled] = iMedia[iOutput].iEnabled;
	Pmb8876Dsp::SetMediaOutput(iOutput);
	MdaifRoutesChanged(iOutput, aInput);
}

void AudioAccessoryChanged(TWiredAccessory aAccessory) {
	switch (aAccessory) {
		case EWiredMono:
			TheAudioServer->SelectRoutes(EDspMonoHeadset, EDspMonoHeadsetMic);
			break;
		case EWiredMusic:
			TheAudioServer->SelectRoutes(EDspMusicCable, EDspInternalMic);
			break;
		case EWiredStereo:
			TheAudioServer->SelectRoutes(EDspStereoHeadset, EDspStereoHeadsetMic);
			break;
		default:
			TheAudioServer->SelectRoutes(EDspLoudspeaker, EDspInternalMic);
			break;
	}
}

TBool AudioAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceAudio && (aMessage == EAudioWriteReq || aMessage == EAudioResetReq))
		return Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Set audio parameters"));
	return ETrue;
}

static TInt ParameterIndex(TUint8 aDevice, TUint8 aParameter, TUint aSession) {
	for (TInt i = 0; i < KParameterCount; ++i) {
		if (KAudioParameters[i].iDevice != aDevice || KAudioParameters[i].iParameter != aParameter)
			continue;
		if (i == EOutputEnabled && MdaifUsesReceiver(aSession))
			return KReceiverEnabled;
		return i;
	}
	return KErrNotFound;
}

TBool DAudioServer::ApplyParameters(const TUint16* aValues) {
	if (aValues[ESpeakerVolume] > 10 || aValues[EReceiverVolume] > 9 ||
		aValues[EOutputEnabled] > 1 || aValues[KReceiverEnabled] > 1)
		return EFalse;
	if (aValues[ESpeakerVolume] != iValues[ESpeakerVolume] || aValues[EReceiverVolume] != iValues[EReceiverVolume] ||
		aValues[EOutputEnabled] != iValues[EOutputEnabled] || aValues[KReceiverEnabled] != iValues[KReceiverEnabled]) {
		TInt speaker = aValues[EOutputEnabled] ? (aValues[ESpeakerVolume] * 15 + 5) / 10 : 0;
		TInt receiver = aValues[KReceiverEnabled] ? ((aValues[EReceiverVolume] + 1) * 15 + 5) / 10 : 0;
		if (Pmb8876Dsp::SetPlaybackVolume(speaker, receiver) != KErrNone)
			return EFalse;
	}
	memcpy(iValues, aValues, sizeof(iValues));
	return ETrue;
}

void DAudioServer::HandleRequest(const TIsiFrame& aRequest) {
	TAudioSession& session = iSessions[aRequest.iData[EIsiSenderObject]];
	if (session.iSession != aRequest.iSenderSession) {
		session.iSession = aRequest.iSenderSession;
		memclr(session.iOpen, sizeof(session.iOpen));
	}
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TUint8 value = length == 2 ? aRequest.iData[EIsiData] : 0;
	TBuf8<6> data;
	switch (aRequest.iData[EIsiMessage]) {
		case EAudioOpenReq:
			data.FillZ(2);
			for (TInt i = 0; i < KClientCount; ++i) {
				if (KClientTypes[i] == value) {
					session.iOpen[i] = ETrue;
					data[0] = i + 1;
					IsiRouter::Reply(aRequest, EAudioOpenResp, data);
					return;
				}
			}
			IsiRouter::Reply(aRequest, EAudioOpenFail, data);
			return;
		case EAudioCloseReq:
			data.FillZ(2);
			if (value && value <= KClientCount && session.iOpen[value - 1]) {
				session.iOpen[value - 1] = EFalse;
				IsiRouter::Reply(aRequest, EAudioCloseResp, data);
			} else {
				IsiRouter::Reply(aRequest, EAudioCloseFail, data);
			}
			return;
		case EAudioReadReq:
			if (length != 2)
				break;
			ReadParameter(aRequest);
			return;
		case EAudioResetReq: {
			const TUint8* request = aRequest.iData + EIsiData;
			data.FillZ(2);
			if (length != 6 || !request[0] || request[0] > KClientCount || !session.iOpen[request[0] - 1]) {
				IsiRouter::Reply(aRequest, EAudioResetFail, data);
				return;
			}
			TInt index = ParameterIndex(request[1], request[2], aRequest.iSenderSession);
			if (index < 0) {
				IsiRouter::Reply(aRequest, EAudioResetFail, data);
				return;
			}
			TUint16 values[KValueCount];
			memcpy(values, iValues, sizeof(values));
			values[index] = 0;
			IsiRouter::Reply(aRequest, ApplyParameters(values) ? EAudioResetResp : EAudioResetFail, data);
			return;
		}
		case EAudioWriteReq: {
			TBool written = WriteParameters(aRequest, session);
			data.FillZ(6);
			IsiRouter::Reply(aRequest, written ? EAudioWriteResp : EAudioWriteFail, data);
			return;
		}
	}
	IsiRouter::NotIdentified(aRequest);
}

void DAudioServer::ReadParameter(const TIsiFrame& aRequest) {
	TUint8 device = aRequest.iData[EIsiData];
	TUint8 parameter = aRequest.iData[EIsiData + 1];
	TBuf8<2 + KParameterSize> data;
	TInt index = ParameterIndex(device, parameter, aRequest.iSenderSession);
	if (index < 0) {
		data.FillZ(6);
		data[0] = device;
		data[1] = parameter;
		IsiRouter::Reply(aRequest, EAudioReadFail, data);
		return;
	}
	data.FillZ(data.MaxLength());
	data[0] = device;
	data[1] = 1;
	data[2] = EParameterValue;
	data[3] = KParameterSize;
	data[4] = parameter;
	data[6] = iValues[index] >> 8;
	data[7] = iValues[index] & 0xFF;
	IsiRouter::Reply(aRequest, EAudioReadResp, data);
}

TBool DAudioServer::WriteParameters(const TIsiFrame& aRequest, const TAudioSession& aSession) {
	TInt length = aRequest.iLength - KIsiHeaderSize;
	const TUint8* request = aRequest.iData + EIsiData;
	if (length < KWriteHeaderSize)
		return EFalse;
	TUint8 id = request[0];
	if (!id || id > KClientCount || !aSession.iOpen[id - 1])
		return EFalse;
	TInt count = request[5];
	if (!count || count > (length - KWriteHeaderSize) / KParameterSize)
		return EFalse;

	TUint16 values[KValueCount];
	memcpy(values, iValues, sizeof(values));
	const TUint8* block = request + KWriteHeaderSize;
	for (TInt i = 0; i < count; ++i, block += KParameterSize) {
		if (block[0] != EParameterWrite || block[1] != KParameterSize)
			return EFalse;
		TInt index = ParameterIndex(request[1], block[2], aRequest.iSenderSession);
		if (index < 0)
			return EFalse;
		TUint16 value = (block[4] << 8) | block[5];
		switch (block[3]) {
			case EAudioSet:
				values[index] = value;
				break;
			case EAudioAnd:
				values[index] &= value;
				break;
			case EAudioOr:
				values[index] |= value;
				break;
			default:
				return EFalse;
		}
	}
	return ApplyParameters(values);
}

TInt AudioStart() {
	TheAudioServer = new DAudioServer;
	if (!TheAudioServer)
		return KErrNoMemory;
	IsiRouter::Register(KResourceAudio, TheAudioServer);
	return KErrNone;
}
