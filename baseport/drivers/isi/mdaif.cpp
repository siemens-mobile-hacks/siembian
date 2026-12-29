#include <kernel/kern_priv.h>
#include <audioengine.h>
#include "isi.h"
#include "tone_protocol.h"
#include "tonesequence.h"
#include "../s60mdaif/mdaif.h"

const TUint8 KResourceMdaif = 0xF3;
const TUint8 KResourceAmr = 0xE8;

enum TAmrMessage {
	EAmrConfigReq = 0x19,
	EAmrConfigResp = 0x1A,
	EAmrConfigFail = 0x1B,
	EAmrStartReq = 0x1C,
	EAmrData = 0x1D,
	EAmrStopReq = 0x1E,
	EAmrStopResp = 0x1F
};

const TUint KAmrFirstMode = 3;
const TInt KAmrHeaderBytes = 6;
const TInt KAmrRecordBytes = 36;
const TInt KAmrQueueLimit = 8;

enum TMdaifMessage {
	EMdaifBuffersReq = 0x30,
	EMdaifBuffersResp = 0x31,
	EMdaifStreamReq = 0x32,
	EMdaifStreamResp = 0x33,
	EMdaifWriteReq = 0x34,
	EMdaifWriteResp = 0x35,
	EMdaifReadReq = 0x36,
	EMdaifReadResp = 0x37,
	EMdaifOpenReq = 0x3B,
	EMdaifOpenResp = 0x3C,
	EMdaifCloseReq = 0x3D,
	EMdaifCloseResp = 0x3E,
	EMdaifRoutesReq = 0x3F,
	EMdaifRoutesResp = 0x40,
	EMdaifGainReq = 0x41,
	EMdaifGainResp = 0x42,
	EMdaifEffectsReq = 0x51,
	EMdaifEffectsResp = 0x52
};

enum TMdaifOperation {
	EMdaifStop = 1,
	EMdaifStart = 2
};

const TUint16 KMdaifRate8000 = 0x0002;
const TUint16 KMdaifRate44100 = 0x0100;
const TUint16 KMdaifRate48000 = 0x0200;
const TInt KMdaifCaptureSlot = 3;
const TInt KCaptureBytes = KAudioCaptureSamples * sizeof(TInt16);
const TInt KVoiceBlockBytes = KAudioReceiverWords * sizeof(TInt16);
const TInt KPositionStep = 5;
__ASSERT_COMPILE(KMdaifBufferSize % KCaptureBytes == 0);
__ASSERT_COMPILE(KMdaifBufferSize == KPcmWriteBlocks * KMdaifBlockBytes);
__ASSERT_COMPILE(KMdaifChannelSamples == KPcmBlockFrames);
__ASSERT_COMPILE(KMdaifVoiceBytes == 2 * KVoiceBlockBytes);

enum TMdaifRoute {
	ENoRoute,
	ESpeaker,
	EReceiver,
	EMicrophone,
	EPcmMicrophone
};

static TLinAddr TheBuffers[KMdaifSlotCount];
static TMdaifMapping* TheDirectories;
static TUint32 TheMediaPosition;

// The playback of one slot
class TMdaifPlayback : public MPlaybackClient {
public:
	TMdaifPlayback(TInt aSlot, TPlaybackKind aKind);
	virtual void PlaybackOpened(TInt aResult);
	virtual void PlaybackWritten();
	virtual void PlaybackAdvanced(TInt aBlocks);
	virtual void PlaybackStopped(TInt aReason);
	void Start(const TIsiFrame& aRequest);
	void Restart(const TIsiFrame& aRequest);
	void Stop(const TIsiFrame& aRequest);
	TBool Write(const TIsiFrame& aRequest);
	void Abandon();
	void CheckOwner();
	TBool IsOwner(const TIsiFrame& aRequest) const;
	TInt iSlot;
	TPlaybackStream iStream;
private:
	TInt Open(const TIsiFrame& aRequest);
	TPlaybackKind iKind;
	TInt iFirstBlock;
	TUint16 iRate;
	TBool iStarting;
	TBool iWriting;
	TIsiFrame iRequest;
};

class TMdaifCapture : public MCaptureClient {
public:
	TMdaifCapture() : iStream(*this) {
	}
	virtual TBool Captured(const TDesC8& aData);
	virtual void CaptureStopped();
	TInt Start(const TIsiFrame& aRequest);
	TInt Stop(const TIsiFrame& aRequest);
	TBool Read(const TIsiFrame& aRequest, TBool aSeparateReader);
	void Abandon();
	void CheckOwner();
	void Unmap(TLinAddr aBase);
	TCaptureStream iStream;
private:
	TInt Open(const TIsiFrame& aRequest);
	TBool IsAmr() const;
	TBool Publish();
	TBool SendAmrFrame(const TDesC8& aFrame);
	TLinAddr iBase;
	TBool iPending;
	TBool iAvailable;
	TInt iSlot;
	TUint iPosition;
	TUint8 iSamples[KCaptureBytes];
	TIsiFrame iReader;
	TIsiFrame iRequest;
};

class TMdaifTone : public MToneClient {
public:
	TMdaifTone() : iStream(*this) {
	}
	virtual void ToneStarted(TInt aResult);
	virtual void ToneEnded();
	void HandleRequest(const TIsiFrame& aRequest);
	void CheckOwner();
private:
	TInt Play(const TIsiFrame& aRequest);
	void SetVolume(const TIsiFrame& aRequest);
	void Stop(const TIsiFrame& aRequest);
	TBool IsOwner(const TIsiFrame& aRequest) const;
	TToneStream iStream;
	TBool iStarting;
	TIsiFrame iRequest;
	TToneNote iNotes[KToneMaxNotes];
};

class DMdaifServer : public DBase, public MIsiServer {
public:
	DMdaifServer();
	virtual void SessionClosed(TUint aSession);
	virtual void HandleRequest(const TIsiFrame& aRequest);
	void Unmap(TLinAddr aBase);
	TUint iReceiverSession;
	TMdaifRoute iRoute;
private:
	static void CheckOwners(TAny* aSelf);
	TMdaifPlayback* FindPlayback(TInt aSlot);
	void HandlePlayback(const TIsiFrame& aRequest);
	void HandleAmr(const TIsiFrame& aRequest);
	TBool HandleMdaif(const TIsiFrame& aRequest);
	TBool ControlStream(const TIsiFrame& aRequest);
	TBool SetRoutes(const TIsiFrame& aRequest);
	TBool SetGain(const TIsiFrame& aRequest);
	TBool HasMicrophoneRoute() const;
	TDfc iCheck;
	TMdaifCapture iCapture;
	TMdaifTone iTone;
	TMdaifPlayback iMedia;
	TMdaifPlayback iVoice;
	TMdaifPlayback iMixer;
	TMdaifPlayback iOverlay;
};

static DMdaifServer* TheMdaifServer;

TBool MdaifUsesReceiver(TUint aSession) {
	return TheMdaifServer && TheMdaifServer->iReceiverSession == aSession;
}

EXPORT_C void Mdaif::MapDirectory(TMdaifMapping& aMapping) {
	aMapping.iDirectory->iCount = 1;
	aMapping.iDirectory->iId = 2;
	aMapping.iDirectory->iPosition = TheMediaPosition;
	aMapping.iNext = TheDirectories;
	TheDirectories = &aMapping;
}

EXPORT_C TInt Mdaif::Map(TInt aSlot, TLinAddr aBase) {
	if (aSlot < 0 || aSlot >= KMdaifSlotCount)
		return KErrArgument;
	if (TheBuffers[aSlot] && TheBuffers[aSlot] != aBase)
		return KErrInUse;
	for (TInt i = 0; i < KMdaifSlotCount; ++i) {
		if (TheBuffers[i] == aBase && i != aSlot && (i >= KMdaifBufferCount || aSlot >= KMdaifBufferCount))
			return KErrInUse;
	}
	TheBuffers[aSlot] = aBase;
	return KErrNone;
}

EXPORT_C void Mdaif::Unmap(TLinAddr aBase) {
	TMdaifMapping** link = &TheDirectories;
	while (*link && (*link)->iBase != aBase)
		link = &(*link)->iNext;
	if (*link)
		*link = (*link)->iNext;
	TheMdaifServer->Unmap(aBase);
	for (TInt i = 0; i < KMdaifSlotCount; ++i) {
		if (TheBuffers[i] == aBase)
			TheBuffers[i] = 0;
	}
}

static TUint16 GetUint16(const TUint8* aData) {
	return (aData[0] << 8) | aData[1];
}

static void PutUint32(TUint8* aData, TUint32 aValue) {
	aData[0] = aValue >> 24;
	aData[1] = aValue >> 16;
	aData[2] = aValue >> 8;
	aData[3] = aValue;
}

static TLinAddr SlotAddress(TInt aSlot) {
	return TheBuffers[aSlot] + (aSlot >= KMdaifBufferCount ? 0 : aSlot * KMdaifBufferSize);
}

static TInt RateHz(TUint16 aRate) {
	switch (aRate) {
		case KMdaifRate8000:
			return 8000;
		case KMdaifRate44100:
			return 44100;
		case KMdaifRate48000:
			return 48000;
		default:
			return KErrNotSupported;
	}
}

static TBool ReplyStream(const TIsiFrame& aRequest, TBool aSuccess) {
	const TUint8* data = aRequest.iData + EIsiData;
	TBuf8<6> reply;
	reply.Append(data, 2);
	reply.Append(0);
	reply.Append(aSuccess ? 0 : 1);
	reply.Append(data + 8, 2);
	return IsiRouter::Reply(aRequest, EMdaifStreamResp, reply);
}

TMdaifPlayback::TMdaifPlayback(TInt aSlot, TPlaybackKind aKind)
	: iSlot(aSlot), iStream(*this), iKind(aKind) {
}

TBool TMdaifPlayback::IsOwner(const TIsiFrame& aRequest) const {
	return iRequest.iSender.iSession == aRequest.iSender.iSession;
}

TInt TMdaifPlayback::Open(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TUint16 rate = GetUint16(data + 8);
	TInt channels = iKind == EVoicePlayback ? 0 : 1;
	if (GetUint16(data + 4) != channels || !TheBuffers[iSlot])
		return KErrArgument;
	TInt r = iStream.Open(iKind, RateHz(rate));
	if (r != KErrNone && r != KRequestPending)
		return r;
	iRequest = aRequest;
	iRate = rate;
	iFirstBlock = 0;
	iWriting = EFalse;
	iStarting = r == KRequestPending;
	return r;
}

void TMdaifPlayback::Start(const TIsiFrame& aRequest) {
	TInt r = Open(aRequest);
	if (r == KRequestPending)
		return;
	if (!ReplyStream(aRequest, r == KErrNone) && r == KErrNone)
		iStream.Close();
}

void TMdaifPlayback::Restart(const TIsiFrame& aRequest) {
	if (!iStarting)
		iStream.Close();
	Start(aRequest);
}

void TMdaifPlayback::Stop(const TIsiFrame& aRequest) {
	if (iStarting)
		ReplyStream(iRequest, EFalse);
	iStarting = EFalse;
	ReplyStream(aRequest, iStream.Close() == KErrNone);
}

void TMdaifPlayback::Abandon() {
	iStarting = EFalse;
	iStream.Close();
}

void TMdaifPlayback::CheckOwner() {
	if (iStream.IsOpen() && !IsiRouter::IsAttached(iRequest))
		Abandon();
}

void TMdaifPlayback::PlaybackOpened(TInt aResult) {
	iStarting = EFalse;
	if (aResult == KErrDisconnected && iKind != EMediaPlayback) {
		IsiRouter::Reply(iRequest, KPlaybackDisconnected, KNullDesC8);
	} else {
		ReplyStream(iRequest, aResult == KErrNone);
	}
}

void TMdaifPlayback::PlaybackWritten() {
	iWriting = EFalse;
	IsiRouter::Reply(iRequest, EMdaifWriteResp, TPtrC8(iRequest.iData + EIsiData, 6));
}

void TMdaifPlayback::PlaybackAdvanced(TInt aBlocks) {
	TBool overlay = iKind == EOverlayPlayback;
	if (!overlay)
		TheMediaPosition += aBlocks * KPositionStep;
	for (TMdaifMapping* map = TheDirectories; map; map = map->iNext) {
		if (map->iBase == TheBuffers[KMdaifSecondarySlot]) {
			if (overlay)
				map->iDirectory->iPosition += aBlocks * KPositionStep;
		} else if (!overlay) {
			map->iDirectory->iPosition = TheMediaPosition;
		}
	}
}

void TMdaifPlayback::PlaybackStopped(TInt aReason) {
	if (!iWriting)
		return;
	iWriting = EFalse;
	if (aReason == KErrDisconnected && iKind != EMediaPlayback) {
		IsiRouter::Reply(iRequest, KPlaybackDisconnected, KNullDesC8);
	} else {
		IsiRouter::NotIdentified(iRequest);
	}
}

TBool TMdaifPlayback::Write(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (!iStream.IsOpen() || !IsOwner(aRequest) || iStarting || iWriting)
		return EFalse;
	TBool voice = iKind == EVoicePlayback;
	if (GetUint16(data + 2) || GetUint16(data + 8) != (voice ? 0 : 1) || GetUint16(data + 10) != iRate)
		return EFalse;
	TInt blockBytes = voice ? KVoiceBlockBytes : KMdaifBlockBytes;
	TInt ringBlocks = Mdaif::BufferSize(iSlot) / blockBytes;
	TInt position = GetUint16(data + 4);
	TInt end = position / blockBytes;
	if (position % blockBytes || end >= ringBlocks)
		return EFalse;

	TPcmWrite write;
	memclr(&write, sizeof(write));
	if (iKind == EMixerPlayback) {
		if (position || (data[13] & ~(KMdaifResetEq | KMdaifWidening)))
			return EFalse;
		write.iEffects.iResetEqualizer = data[13] & KMdaifResetEq;
		write.iEffects.iWidening = (data[13] & KMdaifWidening) != 0;
		for (TInt i = 0; i < KEqualizerBands; ++i) {
			TInt gain = GetUint16(data + 14 + i * 2);
			if (gain < KEqualizerMinQ12 || gain > KEqualizerMaxQ12)
				return EFalse;
			write.iEffects.iGainsQ12[i] = gain;
		}
	}
	write.iRing = reinterpret_cast<const TAny*>(SlotAddress(iSlot));
	write.iRingBlocks = ringBlocks;
	write.iFirstBlock = iFirstBlock;
	write.iBlockCount = end > iFirstBlock ? end - iFirstBlock : end + ringBlocks - iFirstBlock;
	iFirstBlock = end;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize + 6);
	iWriting = ETrue;
	if (iStream.Write(write) == KErrNone)
		return ETrue;
	iWriting = EFalse;
	return EFalse;
}

TBool TMdaifCapture::IsAmr() const {
	return iRequest.iData[EIsiResource] == KResourceAmr;
}

TInt TMdaifCapture::Open(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (aRequest.iData[EIsiResource] == KResourceAmr) {
		TUint mode = GetUint16(data);
		if (mode < KAmrFirstMode || mode > KAmrFirstMode + EAmr1220)
			return KErrArgument;
		return iStream.OpenAmr(TAmrMode(mode - KAmrFirstMode));
	}
	if (GetUint16(data + 8) != KMdaifRate8000 || GetUint16(data + 4))
		return KErrArgument;
	TInt slot = GetUint16(data);
	if (!TheBuffers[slot])
		return KErrNotReady;
	TInt r = iStream.OpenPcm();
	if (r == KErrNone) {
		iSlot = slot;
		iBase = TheBuffers[slot];
	}
	return r;
}

TInt TMdaifCapture::Start(const TIsiFrame& aRequest) {
	CheckOwner();
	TInt r = Open(aRequest);
	if (r != KErrNone)
		return r;
	iPosition = 0;
	iPending = EFalse;
	iAvailable = EFalse;
	iReader.iSender.iSession = 0;
	iRequest.iSender = aRequest.iSender;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize);
	return KErrNone;
}

void TMdaifCapture::Abandon() {
	iStream.Close();
	if (iPending && iReader.iSender.iSession == iRequest.iSender.iSession)
		IsiRouter::NotIdentified(iReader);
	iPending = EFalse;
}

TInt TMdaifCapture::Stop(const TIsiFrame& aRequest) {
	if (!iStream.IsOpen())
		return KErrNone;
	if (aRequest.iSender.iSession != iRequest.iSender.iSession ||
		aRequest.iData[EIsiResource] != iRequest.iData[EIsiResource])
		return KErrAccessDenied;
	Abandon();
	return KErrNone;
}

void TMdaifCapture::Unmap(TLinAddr aBase) {
	if (iStream.IsOpen() && !IsAmr() && iBase == aBase)
		Abandon();
}

void TMdaifCapture::CheckOwner() {
	if (!iStream.IsOpen())
		return;
	TBool hasReader = !iReader.iSender.iSession || IsiRouter::IsAttached(iReader);
	if (!hasReader || !IsiRouter::IsAttached(iRequest))
		Abandon();
}

TBool TMdaifCapture::Read(const TIsiFrame& aRequest, TBool aSeparateReader) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (!iStream.IsOpen() || iPending || IsAmr())
		return EFalse;
	if (aRequest.iSender.iProcess != iRequest.iSender.iProcess)
		return EFalse;
	if (!aSeparateReader && aRequest.iSender.iSession != iRequest.iSender.iSession)
		return EFalse;
	if (iReader.iSender.iSession && aRequest.iSender.iSession != iReader.iSender.iSession)
		return EFalse;
	if (GetUint16(data) != iSlot)
		return EFalse;
	TUint position = GetUint16(data + 4);
	if (GetUint16(data + 2) || position >= KMdaifBufferSize || position % KCaptureBytes)
		return EFalse;
	if (position != iPosition && (!aSeparateReader || iReader.iSender.iSession))
		return EFalse;
	iPosition = position;
	iReader.iSender = aRequest.iSender;
	memcpy(iReader.iData, aRequest.iData, KIsiHeaderSize);
	iPending = ETrue;
	if (iAvailable && !Publish())
		Abandon();
	return ETrue;
}

TBool TMdaifCapture::Publish() {
	memcpy(reinterpret_cast<TUint8*>(SlotAddress(iSlot)) + iPosition, iSamples, KCaptureBytes);
	iPosition = (iPosition + KCaptureBytes) % KMdaifBufferSize;
	iAvailable = EFalse;
	iPending = EFalse;
	TBuf8<10> reply;
	reply.FillZ(10);
	reply[1] = iSlot;
	PutUint32(&reply[2], iPosition);
	reply[9] = KMdaifRate8000;
	return IsiRouter::Reply(iReader, EMdaifReadResp, reply);
}

TBool TMdaifCapture::SendAmrFrame(const TDesC8& aFrame) {
	TBuf8<KAmrHeaderBytes + KAmrRecordBytes> data;
	data.FillZ(data.MaxLength());
	data[5] = 1;
	memcpy(&data[KAmrHeaderBytes + 1], aFrame.Ptr(), aFrame.Length());
	return IsiRouter::NotifySender(iRequest, KResourceAmr, iRequest.iData[EIsiTransaction], EAmrData, data, KAmrQueueLimit);
}

TBool TMdaifCapture::Captured(const TDesC8& aData) {
	if (IsAmr())
		return SendAmrFrame(aData);
	memcpy(iSamples, aData.Ptr(), KCaptureBytes);
	iAvailable = ETrue;
	return !iPending || Publish();
}

void TMdaifCapture::CaptureStopped() {
	if (iPending)
		IsiRouter::NotIdentified(iReader);
	iPending = EFalse;
	if (IsAmr()) {
		TBuf8<2> reply;
		reply.FillZ(2);
		IsiRouter::Reply(iRequest, EAmrStopResp, reply);
	}
}

static void ReplyTone(const TIsiFrame& aRequest, TUint8 aMessage, TInt aResult) {
	TBuf8<2> data;
	data.FillZ(2);
	data[0] = aResult == KErrNone ? 0 : 1;
	IsiRouter::Reply(aRequest, aMessage, data);
}

TBool TMdaifTone::IsOwner(const TIsiFrame& aRequest) const {
	return iStream.IsPlaying() && iRequest.iSender.iSession == aRequest.iSender.iSession;
}

void TMdaifTone::ToneStarted(TInt aResult) {
	iStarting = EFalse;
	ReplyTone(iRequest, ETonePlayResp, aResult);
}

void TMdaifTone::ToneEnded() {
	ReplyTone(iRequest, EToneEnded, KErrNone);
}

TInt TMdaifTone::Play(const TIsiFrame& aRequest) {
	const TInt KSequenceOffset = 29;
	const TUint8* data = aRequest.iData + EIsiData;
	TInt space = aRequest.iLength - EIsiData - KSequenceOffset;
	if (iStream.IsPlaying())
		return KErrInUse;
	if (space <= 0)
		return KErrArgument;
	TInt length = GetUint16(data + 26);
	if (length > space || data[1] != 2 || data[28] != 1)
		return KErrArgument;
	TBool simba = aRequest.iData[EIsiMessage] == ESimbaTonePlay;
	if (simba && aRequest.iData[EIsiSenderObject] != KSimbaToneChannel)
		return KErrAccessDenied;
	if (!simba && data[0])
		return KErrArgument;
	TPtrC8 sequence(data + KSequenceOffset, length);
	if (ToneSequence::HasNotes(sequence) && (data[9] || data[10]))
		return KErrArgument;
	TInt count = ToneSequence::Decode(sequence, iNotes, KToneMaxNotes);
	if (count < 0)
		return count;
	iRequest.iSender = aRequest.iSender;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize);
	return iStream.Play(iNotes, count, simba ? data[0] : KToneMaxVolume);
}

void TMdaifTone::SetVolume(const TIsiFrame& aRequest) {
	if (aRequest.iLength != KIsiHeaderSize + 2 || !IsOwner(aRequest) || iRequest.iData[EIsiMessage] != ESimbaTonePlay)
		return;
	iStream.SetVolume(aRequest.iData[EIsiData]);
}

void TMdaifTone::Stop(const TIsiFrame& aRequest) {
	if (!IsOwner(aRequest)) {
		ReplyTone(aRequest, EToneStopResp, KErrNone);
		return;
	}
	TInt r = iStream.Stop();
	if (iStarting) {
		ToneStarted(KErrCancel);
		ReplyTone(aRequest, EToneStopResp, r);
	} else {
		ReplyTone(aRequest, EToneStopResp, r);
		ToneEnded();
	}
}

void TMdaifTone::CheckOwner() {
	if (iStream.IsPlaying() && !IsiRouter::IsAttached(iRequest))
		iStream.Stop();
}

void TMdaifTone::HandleRequest(const TIsiFrame& aRequest) {
	switch (aRequest.iData[EIsiMessage]) {
		case ESimbaToneVolume:
			SetVolume(aRequest);
			return;
		case ESimbaTonePlay:
		case ETonePlayReq: {
			TInt r = Play(aRequest);
			if (r == KRequestPending) {
				iStarting = ETrue;
			} else {
				ReplyTone(aRequest, ETonePlayResp, r);
			}
			return;
		}
		case EToneStopReq:
			if (aRequest.iLength != KIsiHeaderSize + 2)
				break;
			Stop(aRequest);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

DMdaifServer::DMdaifServer()
	: iCheck(CheckOwners, this, IsiRouter::DfcQ(EIsiAudioThread), 1), iMedia(KMdaifMediaSlot, EMediaPlayback),
	iVoice(KMdaifVoiceSlot, EVoicePlayback), iMixer(KMdaifPrimarySlot, EMixerPlayback),
	iOverlay(KMdaifSecondarySlot, EOverlayPlayback) {
}

void DMdaifServer::SessionClosed(TUint /*aSession*/) {
	iCheck.Enque();
}

void DMdaifServer::CheckOwners(TAny* aSelf) {
	DMdaifServer& self = *static_cast<DMdaifServer*>(aSelf);
	self.iCapture.CheckOwner();
	self.iTone.CheckOwner();
	self.iMedia.CheckOwner();
	self.iVoice.CheckOwner();
	self.iMixer.CheckOwner();
	self.iOverlay.CheckOwner();
}

void DMdaifServer::Unmap(TLinAddr aBase) {
	iCapture.Unmap(aBase);
	TMdaifPlayback* playbacks[] = { &iMedia, &iVoice, &iMixer, &iOverlay };
	for (TUint i = 0; i < sizeof(playbacks) / sizeof(playbacks[0]); ++i) {
		if (TheBuffers[playbacks[i]->iSlot] == aBase)
			playbacks[i]->Abandon();
	}
}

TMdaifPlayback* DMdaifServer::FindPlayback(TInt aSlot) {
	switch (aSlot) {
		case KMdaifMediaSlot:
			return &iMedia;
		case KMdaifVoiceSlot:
			return &iVoice;
		default:
			return NULL;
	}
}

TBool DMdaifServer::HasMicrophoneRoute() const {
	return iRoute == EMicrophone || iRoute == EPcmMicrophone;
}

static void ReplyBuffers(const TIsiFrame& aRequest) {
	TBuf8<2 + 8 * KMdaifBufferCount> data;
	data.FillZ(data.MaxLength());
	for (TInt i = 0; i < KMdaifBufferCount; ++i) {
		PutUint32(&data[2 + 4 * i], i * KMdaifBufferSize);
		PutUint32(&data[2 + 4 * (KMdaifBufferCount + i)], Mdaif::BufferSize(i));
	}
	IsiRouter::Reply(aRequest, EMdaifBuffersResp, data);
}

static void ReplyHandle(const TIsiFrame& aRequest, TUint8 aMessage) {
	TBuf8<4> reply;
	reply.FillZ(4);
	reply[0] = aRequest.iData[EIsiData];
	reply[1] = aRequest.iData[EIsiData + 1];
	IsiRouter::Reply(aRequest, aMessage, reply);
}

static void ReplyDone(const TIsiFrame& aRequest, TUint8 aMessage) {
	TBuf8<2> reply;
	reply.FillZ(2);
	IsiRouter::Reply(aRequest, aMessage, reply);
}

void DMdaifServer::HandlePlayback(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TInt slot = GetUint16(data);
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt expected = message == EMdaifWriteReq && slot == KMdaifPrimarySlot ? 24 : 14;
	if (length != expected || (slot != KMdaifPrimarySlot && slot != KMdaifSecondarySlot)) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TMdaifPlayback& playback = slot == KMdaifPrimarySlot ? iMixer : iOverlay;
	if (message == EMdaifStreamReq) {
		TInt operation = GetUint16(data + 2);
		if (operation == EMdaifStart) {
			playback.Start(aRequest);
		} else if (operation == EMdaifStop && playback.iStream.IsOpen() && playback.IsOwner(aRequest)) {
			playback.Stop(aRequest);
		} else {
			ReplyStream(aRequest, EFalse);
		}
		return;
	}
	if (message == EMdaifWriteReq && !playback.iStream.IsOpen() && playback.IsOwner(aRequest)) {
		IsiRouter::Reply(aRequest, KPlaybackDisconnected, KNullDesC8);
		return;
	}
	if (message != EMdaifWriteReq || !playback.Write(aRequest))
		IsiRouter::NotIdentified(aRequest);
}

void DMdaifServer::HandleAmr(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TUint8 message = aRequest.iData[EIsiMessage];
	if (message == EAmrConfigReq && length == 10) {
		TUint rate = GetUint16(data + 2);
		TBool valid = GetUint16(data) == 2 && !GetUint16(data + 4) && rate >= KAmrFirstMode &&
			rate <= KAmrFirstMode + EAmr1220;
		TBuf8<2> reply;
		reply.FillZ(2);
		reply[1] = valid ? 0 : 1;
		IsiRouter::Reply(aRequest, valid ? EAmrConfigResp : EAmrConfigFail, reply);
		return;
	}
	if (length == 6 && message == EAmrStartReq && iRoute == EMicrophone && iCapture.Start(aRequest) == KErrNone)
		return;
	if (length == 6 && message == EAmrStopReq && iCapture.Stop(aRequest) == KErrNone) {
		ReplyDone(aRequest, EAmrStopResp);
		return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TBool DMdaifServer::ControlStream(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TInt slot = GetUint16(data);
	TInt operation = GetUint16(data + 2);
	if (slot == KMdaifCaptureSlot || slot == KMdaifRecordingSlot) {
		TInt r = KErrNotReady;
		if (operation == EMdaifStop)
			r = iCapture.Stop(aRequest);
		else if (operation == EMdaifStart && HasMicrophoneRoute())
			r = iCapture.Start(aRequest);
		if (!ReplyStream(aRequest, r == KErrNone) && operation == EMdaifStart && r == KErrNone)
			iCapture.Abandon();
		return ETrue;
	}
	if (slot >= KMdaifBufferCount || (operation != EMdaifStart && operation != EMdaifStop))
		return EFalse;
	TMdaifPlayback* playback = FindPlayback(slot);
	if (playback && playback->iStream.IsOpen() && !playback->IsOwner(aRequest)) {
		ReplyStream(aRequest, EFalse);
		return ETrue;
	}
	if (operation == EMdaifStop) {
		if (playback) {
			playback->Stop(aRequest);
		} else {
			ReplyStream(aRequest, ETrue);
		}
		return ETrue;
	}
	TInt expectedSlot = iRoute == EReceiver ? KMdaifVoiceSlot : KMdaifMediaSlot;
	if (HasMicrophoneRoute() || slot != expectedSlot) {
		ReplyStream(aRequest, EFalse);
		return ETrue;
	}
	playback->Restart(aRequest);
	return ETrue;
}

static TBool FindRoute(const TUint8* aData, TInt aLength, TMdaifRoute& aRoute) {
	aRoute = ENoRoute;
	for (TInt offset = 0; offset + 2 <= aLength; offset += 6) {
		TUint16 source = GetUint16(aData + offset);
		if (source == 0xff)
			return ETrue;
		if (offset + 6 > aLength || GetUint16(aData + offset + 2) != 1)
			return EFalse;
		TUint16 sink = GetUint16(aData + offset + 4);
		if ((source == 11 || source == 18) && sink == 5 && aRoute == ENoRoute) {
			aRoute = source == 11 ? EPcmMicrophone : EMicrophone;
		} else if (source == 4 && sink == 10 && aRoute == ENoRoute) {
			aRoute = EReceiver;
		} else if ((aRoute == ENoRoute || aRoute == ESpeaker) && ((source == 12 && sink == 6) ||
				(source == 13 && sink == 7) || (source == 0 && sink == 14) || (source == 1 && sink == 15))) {
			aRoute = ESpeaker;
		} else {
			return EFalse;
		}
	}
	return EFalse;
}

TBool DMdaifServer::SetRoutes(const TIsiFrame& aRequest) {
	if (iVoice.iStream.IsOpen() && iReceiverSession != aRequest.iSender.iSession)
		return EFalse;
	TMdaifRoute route;
	if (!FindRoute(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize, route))
		return EFalse;
	if (route != iRoute && AudioEngine::IsActive())
		return EFalse;
	iRoute = route;
	iReceiverSession = route == EReceiver ? aRequest.iSender.iSession : 0;
	ReplyDone(aRequest, EMdaifRoutesResp);
	return ETrue;
}

TBool DMdaifServer::SetGain(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (aRequest.iLength != KIsiHeaderSize + 26)
		return EFalse;
	TUint16 target = GetUint16(data + 8);
	TUint16 gain = GetUint16(data + 10);
	TInt exponent = TInt16(GetUint16(data + 12));
	TBool unity = gain == 0x4000 && exponent == 1;
	TBool muted = gain == 0x7000 && exponent == -12;
	if (HasMicrophoneRoute()) {
		if (iVoice.iStream.IsOpen() || target != 5 || !unity)
			return EFalse;
	} else {
		if (!iVoice.iStream.IsOpen() || iReceiverSession != aRequest.iSender.iSession)
			return EFalse;
		if (target != 10 || (!unity && !muted))
			return EFalse;
		iVoice.iStream.SetMuted(muted);
	}
	ReplyDone(aRequest, EMdaifGainResp);
	return ETrue;
}

// The gains are floats from 1/8 to 4
static TInt DecodeGain(const TUint8* aValue) {
	TUint32 bits = (TUint32(aValue[0]) << 24) | (aValue[1] << 16) | (aValue[2] << 8) | aValue[3];
	if (bits < 0x3e000000 || bits > 0x40800000)
		return KErrArgument;
	TInt exponent = (bits >> 23) - 127;
	return ((bits & 0x7fffff) | 0x800000) >> (11 - exponent);
}

static TBool SetEffects(const TUint8* aData, TInt aLength) {
	const TInt KGainOffset = 300;
	const TInt KBandStride = 24;
	TInt gains[KEqualizerBands];
	if (aLength == 10 && !aData[4] && !aData[5]) {
		for (TInt i = 0; i < KEqualizerBands; ++i)
			gains[i] = KEqualizerUnityQ12;
		return AudioEngine::SetEqualizer(gains) == KErrNone;
	}
	if (aLength != 438 || aData[4] || aData[5] != 2 || aData[6] || aData[7] != 0x32 ||
			aData[8] != 1 || aData[9] != 0x94 || aData[410] || aData[411] != 0x33 ||
			aData[412] || aData[413] != 0x44)
		return EFalse;
	for (TInt i = 0; i < KEqualizerBands; ++i) {
		gains[i] = DecodeGain(aData + KGainOffset + i * KBandStride);
		if (gains[i] < 0)
			return EFalse;
	}
	return AudioEngine::SetEqualizer(gains) == KErrNone;
}

TBool DMdaifServer::HandleMdaif(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	switch (aRequest.iData[EIsiMessage]) {
		case EMdaifBuffersReq:
			if (length != 6)
				return EFalse;
			ReplyBuffers(aRequest);
			return ETrue;
		case EMdaifStreamReq:
			return length == 14 && ControlStream(aRequest);
		case EMdaifReadReq:
			return length == 10 && iCapture.Read(aRequest, iRoute == EPcmMicrophone);
		case EMdaifWriteReq: {
			TMdaifPlayback* playback = length == 14 ? FindPlayback(GetUint16(data)) : NULL;
			return playback && playback->Write(aRequest);
		}
		case EMdaifOpenReq:
			if (length < 10 || GetUint16(data + 8) > (length - 10) / 2)
				return EFalse;
			ReplyHandle(aRequest, EMdaifOpenResp);
			return ETrue;
		case EMdaifCloseReq:
			if (length != 6)
				return EFalse;
			ReplyHandle(aRequest, EMdaifCloseResp);
			return ETrue;
		case EMdaifRoutesReq:
			return SetRoutes(aRequest);
		case EMdaifGainReq:
			return SetGain(aRequest);
		case EMdaifEffectsReq:
			if (!SetEffects(data, length))
				return EFalse;
			ReplyDone(aRequest, EMdaifEffectsResp);
			return ETrue;
		default:
			return EFalse;
	}
}

void DMdaifServer::HandleRequest(const TIsiFrame& aRequest) {
	if (!IsiRouter::IsAttached(aRequest))
		return;
	switch (aRequest.iData[EIsiResource]) {
		case KResourceTone:
			iTone.HandleRequest(aRequest);
			break;
		case KResourcePlayback:
			HandlePlayback(aRequest);
			break;
		case KResourceAmr:
			HandleAmr(aRequest);
			break;
		default:
			if (!HandleMdaif(aRequest))
				IsiRouter::NotIdentified(aRequest);
			break;
	}
}

TInt MdaifStart() {
	TheMdaifServer = new DMdaifServer;
	if (!TheMdaifServer)
		return KErrNoMemory;
	IsiRouter::Register(KResourceMdaif, TheMdaifServer, EIsiAudioThread);
	IsiRouter::Register(KResourcePlayback, TheMdaifServer, EIsiAudioThread);
	IsiRouter::Register(KResourceAmr, TheMdaifServer, EIsiAudioThread);
	IsiRouter::Register(KResourceTone, TheMdaifServer, EIsiAudioThread);
	return KErrNone;
}
