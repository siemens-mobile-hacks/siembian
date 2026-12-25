#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "isi.h"
#include "tone.h"
#include "equalizer.h"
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
const TInt KMdaifCaptureTimeoutMs = 500;
__ASSERT_COMPILE(KMdaifBufferSize % (KDspCaptureSamples * sizeof(TInt16)) == 0);
const TInt KMdaifTimeoutMs = 100;
const TInt KReceiverDrainBlocks = 3;
const TInt KSpeakerPrimeWords = KMdaifBufferSize / sizeof(TInt32);
const TInt KSpeakerPrimeMs = 24;
const TInt KToneDrainMs = 60;
const TInt KMdaifReceiverBytes = KDspReceiverWords * sizeof(TInt16);
const TInt KMdaifQueueWords = 12 * KDspPcmWords;
const TInt KMdaifRingWords = KMdaifQueueWords + KSpeakerPrimeWords;
__ASSERT_COMPILE(KMdaifRingWords % KDspPcmWords == 0);
__ASSERT_COMPILE(KMdaifRingWords % KSpeakerPrimeWords == 0);
__ASSERT_COMPILE(KMdaifRingWords % (2 * KMdaifChannelSamples) == 0);
__ASSERT_COMPILE(KMdaifVoiceBytes == 2 * KMdaifReceiverBytes);

class DMdaifServer;

class TMdaifPlayback {
public:
	TMdaifPlayback(DMdaifServer& aServer, TUint aChannel);
	friend class DMdaifServer;
	TInt Stop(TInt aSlot);
	TInt DisconnectMedia(TPlaybackInterruption aReason);
	void SessionClosed();
	TBool SetReceiverGain(const TUint8* aData, TInt aLength);
	TBool SetRoutes(const TUint8* aData, TInt aLength, TBool aSecondaryActive);
	TInt Start(const TIsiFrame& aRequest);
	void Detach();
	void FinishPlaybackOpen(TInt aResult);
	TBool Write(const TIsiFrame& aRequest);
	void Unmap(TLinAddr aBase);
private:
	TBool HasTone() const;
	TBool MixesTone() const;
	static void Refill(TAny* aSelf);
	static void CheckOwner(TAny* aSelf);
	TInt Pump();
	TInt PumpReceiver();
	void CompleteWrite();
	void PublishMediaPosition();
	void CancelRefill();
	TInt WaitForBuffer();
	TInt PrimeSpeaker(TUint32 aTicks);
	TBool HasOwner();
	TBool NeedsPriming() const;
	DMdaifServer& iServer;
	NTimer iTimer;
	TDfc iDfc;
	TDfc iCloseDfc;
	TUint iChannel;
	enum TRoute {
		ENoRoute,
		ESpeaker,
		EReceiver,
		EMicrophone,
		EPcmMicrophone
	};
	TInt iSlot;
	TRoute iRoute;
	TUint16 iRate;
	TBool iReceiverMuted;
	TBool iAttached;
	enum TOpenState { EReady, EWaitingForOpen, EPrimingMedia };
	TOpenState iOpening;
	TBool iPrimingSpeaker;
	TBool iWaitingForGain;
	TBool iPending;
	TUint32 iPosition;
	TUint32 iSubmitted;
	TInt iOffset;
	TUint32 iStarted;
	TInt iSilenceBlocks;
	TInt iConsecutiveSilence;
	TInt iWrites;
	TInt iWords;
	TInt iMediaWords;
	TUint16 iSamples[KMdaifRingWords];
	TIsiFrame iRequest;
};

static NFastMutex TheMapLock;
static TLinAddr TheBuffers[KMdaifSlotCount];
static TMdaifMapping* TheDirectories;
static TUint32 TheMediaPosition;

class TMdaifCapture {
public:
	void SelectInput(TDspCaptureInput aInput);
	TMdaifCapture() : iCheck(CheckOwner, this, IsiRouter::DfcQ(), 1), iReady(Ready, this, IsiRouter::DfcQ(), 1) {
	}
	TInt Start(const TIsiFrame& aRequest);
	TInt Stop(const TIsiFrame* aRequest = NULL);
	TBool Read(const TIsiFrame& aRequest, TBool aSeparateReader);
	void Unmap(TLinAddr aBase);
	TDfc iCheck;
	TBool iOpen;
private:
	static void Ready(TAny* aSelf);
	static void CheckOwner(TAny* aSelf);
	TInt Arm();
	TBool Publish();
	TBool SendAmrFrame();
	void Abort();
	TDspCaptureInput iRequestedInput;
	TDspCaptureInput iInput;
	TDfc iReady;
	NTimer iTimer;
	TLinAddr iBase;
	TBool iPending;
	TBool iAvailable;
	TInt iSlot;
	TUint iPosition;
	TInt16 iSamples[KDspCaptureSamples];
	TIsiFrame iReader;
	TIsiFrame iRequest;
};

class DMdaifServer : public DBase, public MIsiServer {
public:
	DMdaifServer() : iPrimary(*this, 0), iSecondary(*this, 1), iNoteDfc(AdvanceTone, this, IsiRouter::DfcQ(), 1) {
	}
	virtual void SessionClosed(TUint aSession);
	virtual void HandleRequest(const TIsiFrame& aRequest);
	static void AudioOpened(TInt aResult);
	TInt DisconnectOutput(TPlaybackInterruption aReason);
	TDspMediaOutput iOutput;
	TUint iReceiverSession;
	TBool iSpeech;
	TMdaifCapture iCapture;
	TMdaifPlayback iPrimary;
	TMdaifPlayback iSecondary;
private:
	friend class TMdaifPlayback;
	TInt ProcessEffects(TMdaifPlayback& stream, TUint16* aBuffer, TInt aWords);
	struct TProfile {
		TInt iGains[5];
		TBool iReset;
		TBool iWidening;
	};
	TProfile iProfiles[KMdaifRingWords / KSpeakerPrimeWords];
	TMdaifEqualizer iEqualizer;
	TInt iDspGains[5];
	TBool iDspActive;
	TBool iSoftwareHistory;
	TBool iSoftwareOnly;
	void HandleTone(const TIsiFrame& aRequest);
	void FinishToneStart(const TIsiFrame& aRequest, TBool aAccepted);
	static void AdvanceTone(TAny* aSelf);
	TInt StartNote();
	TInt SilenceTone();
	void EndTone(TBool aNotify);
	TMdaifPlayback* iToneStream;
	TTone iTone;
	NTimer iNoteTimer;
	TDfc iNoteDfc;
	TBool iDraining;
};

static DMdaifServer* TheMdaifServer;

TBool MdaifUsesReceiver(TUint aSession) {
	return TheMdaifServer && TheMdaifServer->iReceiverSession == aSession;
}

TBool MdaifAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceTone)
		return Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Play tone"));
	if (aResource == KResourcePlayback)
		return Mdaif::CheckPlayback(&Kern::CurrentProcess());
	if (aResource == KResourceAmr)
		return Mdaif::CheckAccess(&Kern::CurrentProcess());
	if (aResource == KResourceMdaif && (aMessage == EMdaifStreamReq || aMessage == EMdaifWriteReq || aMessage == EMdaifReadReq ||
			aMessage == EMdaifRoutesReq || aMessage == EMdaifGainReq || aMessage == EMdaifEffectsReq))
		return Mdaif::CheckAccess(&Kern::CurrentProcess());
	return ETrue;
}

EXPORT_C TInt Mdaif::MapDirectory(TMdaifMapping& aMapping) {
	if (!TheMdaifServer)
		return KErrNotReady;
	NKern::FMWait(&TheMapLock);
	aMapping.iDirectory->iCount = 1;
	aMapping.iDirectory->iId = 2;
	aMapping.iDirectory->iPosition = TheMediaPosition;
	aMapping.iNext = TheDirectories;
	TheDirectories = &aMapping;
	NKern::FMSignal(&TheMapLock);
	return KErrNone;
}

EXPORT_C TInt Mdaif::Map(TInt aSlot, TLinAddr aBase) {
	if (!TheMdaifServer)
		return KErrNotReady;
	if (aSlot < 0 || aSlot >= KMdaifSlotCount)
		return KErrArgument;
	NKern::FMWait(&TheMapLock);
	TInt r = KErrNone;
	if (TheBuffers[aSlot] && TheBuffers[aSlot] != aBase)
		r = KErrInUse;
	for (TInt i = 0; i < KMdaifSlotCount; ++i) {
		if (TheBuffers[i] == aBase && i != aSlot && (i >= KMdaifBufferCount || aSlot >= KMdaifBufferCount))
			r = KErrInUse;
	}
	if (r == KErrNone)
		TheBuffers[aSlot] = aBase;
	NKern::FMSignal(&TheMapLock);
	return r;
}

EXPORT_C void Mdaif::Unmap(TLinAddr aBase) {
	if (!TheMdaifServer)
		return;
	NKern::FMWait(&TheMapLock);
	TMdaifMapping** link = &TheDirectories;
	while (*link && (*link)->iBase != aBase)
		link = &(*link)->iNext;
	if (*link)
		*link = (*link)->iNext;
	TheMdaifServer->iCapture.Unmap(aBase);
	TheMdaifServer->iPrimary.Unmap(aBase);
	TheMdaifServer->iSecondary.Unmap(aBase);
	for (TInt i = 0; i < KMdaifSlotCount; ++i) {
		if (TheBuffers[i] == aBase)
			TheBuffers[i] = 0;
	}
	NKern::FMSignal(&TheMapLock);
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

static TInt BufferOffset(TInt aSlot) {
	return aSlot >= KMdaifBufferCount ? 0 : aSlot * KMdaifBufferSize;
}

TInt TMdaifCapture::Start(const TIsiFrame& aRequest) {
	if (!IsiRouter::IsAttached(aRequest))
		return KErrCancel;
	if (iOpen) {
		if (IsiRouter::IsAttached(iRequest))
			return KErrInUse;
		TInt close = Stop();
		if (close != KErrNone)
			return close;
	}

	const TUint8* data = aRequest.iData + EIsiData;
	TInt r;
	if (aRequest.iData[EIsiResource] == KResourceAmr) {
		TUint mode = GetUint16(data);
		if (mode < KAmrFirstMode || mode > KAmrFirstMode + EDspAmr1220)
			return KErrArgument;
		r = Pmb8876Dsp::OpenAmrCapture(TDspAmrMode(mode - KAmrFirstMode), iRequestedInput);
	} else {
		if (GetUint16(data + 8) != KMdaifRate8000 || GetUint16(data + 4))
			return KErrArgument;
		NKern::FMWait(&TheMapLock);
		iSlot = GetUint16(data);
		iBase = TheBuffers[iSlot];
		TBool mapped = iBase != 0;
		NKern::FMSignal(&TheMapLock);
		if (!mapped)
			return KErrNotReady;
		r = Pmb8876Dsp::OpenCapture(iRequestedInput);
	}
	if (r != KErrNone)
		return r;
	iOpen = ETrue;
	iInput = iRequestedInput;
	iPosition = 0;
	iReader.iSenderSession = 0;
	iRequest.iSenderProcess = aRequest.iSenderProcess;
	iRequest.iSenderSession = aRequest.iSenderSession;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize);
	r = Arm();
	if (r != KErrNone)
		Stop();
	return r;
}

TInt TMdaifCapture::Arm() {
	TInt r = iTimer.OneShot(NKern::TimerTicks(KMdaifCaptureTimeoutMs), iReady);
	if (r == KErrNone)
		Pmb8876Dsp::NotifyCapture(&iReady);
	return r;
}

TInt TMdaifCapture::Stop(const TIsiFrame* aRequest) {
	if (!iOpen)
		return KErrNone;
	if (aRequest && (aRequest->iSenderSession != iRequest.iSenderSession ||
		aRequest->iData[EIsiResource] != iRequest.iData[EIsiResource])) {
		return KErrAccessDenied;
	}
	iOpen = EFalse;
	Pmb8876Dsp::NotifyCapture(NULL);
	iTimer.Cancel();
	iReady.Cancel();
	if (iPending && iReader.iSenderSession == iRequest.iSenderSession)
		IsiRouter::NotIdentified(iReader);
	iPending = EFalse;
	iAvailable = EFalse;
	NKern::FMWait(&TheMapLock);
	iBase = 0;
	NKern::FMSignal(&TheMapLock);
	return Pmb8876Dsp::CloseCapture();
}

void TMdaifCapture::Unmap(TLinAddr aBase) {
	if (iBase == aBase) {
		iBase = 0;
		iCheck.Enque();
	}
}

void TMdaifCapture::CheckOwner(TAny* aSelf) {
	TMdaifCapture& stream = *static_cast<TMdaifCapture*>(aSelf);
	NKern::FMWait(&TheMapLock);
	TBool mapped = stream.iRequest.iData[EIsiResource] == KResourceAmr || stream.iBase != 0;
	NKern::FMSignal(&TheMapLock);
	if (stream.iOpen && (!mapped || !IsiRouter::IsAttached(stream.iRequest) ||
		(stream.iReader.iSenderSession && !IsiRouter::IsAttached(stream.iReader))))
		stream.Stop();
}

TBool TMdaifCapture::Read(const TIsiFrame& aRequest, TBool aSeparateReader) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (!iOpen || iPending || iRequest.iData[EIsiResource] != KResourceMdaif)
		return EFalse;
	if (aRequest.iSenderProcess != iRequest.iSenderProcess)
		return EFalse;
	if (!aSeparateReader && aRequest.iSenderSession != iRequest.iSenderSession)
		return EFalse;
	if (iReader.iSenderSession && aRequest.iSenderSession != iReader.iSenderSession)
		return EFalse;
	if (GetUint16(data) != iSlot)
		return EFalse;
	TUint position = GetUint16(data + 4);
	if (GetUint16(data + 2) || position >= KMdaifBufferSize || position % sizeof(iSamples))
		return EFalse;
	if (position != iPosition && (!aSeparateReader || iReader.iSenderSession))
		return EFalse;
	iPosition = position;
	iReader.iSenderSession = aRequest.iSenderSession;
	memcpy(iReader.iData, aRequest.iData, KIsiHeaderSize);
	iPending = ETrue;
	if (iAvailable && !Publish())
		Stop();
	return ETrue;
}

TBool TMdaifCapture::Publish() {
	NKern::FMWait(&TheMapLock);
	if (!iBase) {
		NKern::FMSignal(&TheMapLock);
		return EFalse;
	}
	TUint8* ring = reinterpret_cast<TUint8*>(iBase) + BufferOffset(iSlot);
	memcpy(ring + iPosition, iSamples, sizeof(iSamples));
	NKern::FMSignal(&TheMapLock);
	iPosition = (iPosition + sizeof(iSamples)) % KMdaifBufferSize;
	iAvailable = EFalse;
	iPending = EFalse;
	TBuf8<10> reply;
	reply.FillZ(10);
	reply[1] = iSlot;
	PutUint32(&reply[2], iPosition);
	reply[9] = KMdaifRate8000;
	return IsiRouter::Reply(iReader, EMdaifReadResp, reply);
}

TBool TMdaifCapture::SendAmrFrame() {
	TBuf8<KAmrHeaderBytes + KAmrRecordBytes> data;
	data.FillZ(data.MaxLength());
	data[5] = 1;
	TPtr8 frame(&data[KAmrHeaderBytes + 1], KDspAmrMaxBytes);
	TInt r = Pmb8876Dsp::ReadAmrFrame(frame);
	if (r != KErrNone)
		return EFalse;
	return IsiRouter::NotifySender(iRequest, KResourceAmr, iRequest.iData[EIsiTransaction], EAmrData, data, KAmrQueueLimit);
}

void TMdaifCapture::Ready(TAny* aSelf) {
	TMdaifCapture& stream = *static_cast<TMdaifCapture*>(aSelf);
	stream.iTimer.Cancel();
	Pmb8876Dsp::NotifyCapture(NULL);
	stream.iReady.Cancel();
	TBool delivered;
	if (stream.iRequest.iData[EIsiResource] == KResourceAmr) {
		delivered = stream.SendAmrFrame();
	} else {
		stream.iAvailable = Pmb8876Dsp::ReadCapture(stream.iSamples, KDspCaptureSamples) == KErrNone;
		delivered = stream.iAvailable && (!stream.iPending || stream.Publish());
	}
	if (!delivered || stream.Arm() != KErrNone)
		stream.Abort();
}

void TMdaifCapture::Abort() {
	if (iPending && iReader.iSenderSession != iRequest.iSenderSession)
		IsiRouter::NotIdentified(iReader);
	Stop();
	if (iRequest.iData[EIsiResource] == KResourceAmr) {
		TBuf8<2> reply;
		reply.FillZ(2);
		IsiRouter::Reply(iRequest, EAmrStopResp, reply);
	}
}

void TMdaifCapture::SelectInput(TDspCaptureInput aInput) {
	iRequestedInput = aInput;
	if (iOpen && iInput != EDspInternalMic && iInput != aInput)
		Abort();
}

TMdaifPlayback::TMdaifPlayback(DMdaifServer& aServer, TUint aChannel)
	: iServer(aServer), iDfc(Refill, this, IsiRouter::DfcQ(), 1),
	iCloseDfc(CheckOwner, this, IsiRouter::DfcQ(), 1), iChannel(aChannel), iSlot(-1) {
}

TBool TMdaifPlayback::HasTone() const {
	return iServer.iToneStream == this && iServer.iTone.IsActive();
}

TBool TMdaifPlayback::MixesTone() const {
	return iOpening != EPrimingMedia && iServer.iToneStream == this && iServer.iTone.UsesPcm();
}

void TMdaifPlayback::Unmap(TLinAddr aBase) {
	if (iSlot >= 0 && TheBuffers[iSlot] == aBase) {
		iAttached = EFalse;
		iCloseDfc.Enque();
	}
}

TBool TMdaifPlayback::HasOwner() {
	NKern::FMWait(&TheMapLock);
	TBool attached = iAttached;
	NKern::FMSignal(&TheMapLock);
	return attached;
}

void DMdaifServer::SessionClosed(TUint /*aSession*/) {
	iCapture.iCheck.Enque();
	iPrimary.SessionClosed();
	iSecondary.SessionClosed();
}

void TMdaifPlayback::SessionClosed() {
	iCloseDfc.Enque();
}

void TMdaifPlayback::CheckOwner(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	if (stream.HasTone() && stream.iServer.iTone.IsDetached()) {
		stream.iServer.SilenceTone();
		stream.iServer.EndTone(EFalse);
	}
	if (stream.iSlot >= 0 && (!stream.HasOwner() || !IsiRouter::IsAttached(stream.iRequest)))
		stream.Stop(stream.iSlot);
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

TInt TMdaifPlayback::DisconnectMedia(TPlaybackInterruption aReason) {
	if (iSlot == KMdaifMediaSlot && aReason == KPlaybackDisconnected) {
		if (iPending)
			IsiRouter::NotIdentified(iRequest);
		return Stop(iSlot);
	}
	if (iSlot != KMdaifPrimarySlot && iSlot != KMdaifSecondarySlot)
		return KErrNone;
	if (iPending || iOpening == EWaitingForOpen)
		IsiRouter::Reply(iRequest, aReason, KNullDesC8);
	if (iOpening == EWaitingForOpen)
		iOpening = EReady;
	return Stop(iSlot);
}

TInt TMdaifPlayback::Stop(TInt aSlot) {
	if (iSlot < 0 || aSlot != iSlot)
		return KErrNone;
	if (iOpening == EWaitingForOpen)
		ReplyStream(iRequest, EFalse);
	CancelRefill();
	TInt r = KErrNone;
	if (HasTone()) {
		TMdaifPlayback& other = iChannel ? iServer.iPrimary : iServer.iSecondary;
		if (other.iSlot >= 0 && !MixesTone()) {
			iServer.iToneStream = &other;
		} else {
			r = iServer.SilenceTone();
			iServer.EndTone(ETrue);
		}
	}
	iOpening = EReady;
	iPending = EFalse;
	iPosition = 0;
	iWords = 0;
	iMediaWords = 0;
	iOffset = 0;
	if (iSlot == KMdaifSecondarySlot)
		Kern::Printf("Mdaif PCM1: %d writes", iWrites);
	if (iSlot == KMdaifMediaSlot || iSlot == KMdaifPrimarySlot) {
		iServer.iEqualizer.Reset();
		iServer.iDspActive = EFalse;
		iServer.iSoftwareHistory = EFalse;
		iServer.iSoftwareOnly = EFalse;
	}
	iRate = 0;
	iReceiverMuted = EFalse;
	Detach();
	TInt close = Pmb8876Dsp::ClosePlayback(iChannel);
	Kern::Printf("Mdaif: %d writes, %u ticks, %d silence blocks, close %d",
		iWrites, NKern::TickCount() - iStarted, iSilenceBlocks, close);
	return r == KErrNone ? close : r;
}

TBool TMdaifPlayback::SetReceiverGain(const TUint8* aData, TInt aLength) {
	if (iRate != KMdaifRate8000 || aLength != 26 || GetUint16(aData + 8) != 10)
		return EFalse;
	TUint16 gain = GetUint16(aData + 10);
	TInt exponent = TInt16(GetUint16(aData + 12));
	if (gain == 0x4000 && exponent == 1) {
		iReceiverMuted = EFalse;
	} else if (gain == 0x7000 && exponent == -12) {
		iReceiverMuted = ETrue;
	} else {
		return EFalse;
	}
	return ETrue;
}

TBool TMdaifPlayback::SetRoutes(const TUint8* aData, TInt aLength, TBool aSecondaryActive) {
	TRoute route = ENoRoute;
	for (TInt offset = 0; offset + 2 <= aLength; offset += 6) {
		TUint16 source = GetUint16(aData + offset);
		if (source == 0xff) {
			if ((iSlot >= 0 || aSecondaryActive) && route != iRoute)
				return EFalse;
			iRoute = route;
			return ETrue;
		}
		if (offset + 6 > aLength || GetUint16(aData + offset + 2) != 1)
			return EFalse;
		TUint16 sink = GetUint16(aData + offset + 4);
		if ((source == 11 || source == 18) && sink == 5 && route == ENoRoute) {
			route = source == 11 ? EPcmMicrophone : EMicrophone;
		} else if (source == 4 && sink == 10 && route == ENoRoute) {
			route = EReceiver;
		} else if ((route == ENoRoute || route == ESpeaker) && ((source == 12 && sink == 6) || (source == 13 && sink == 7) ||
				(source == 0 && sink == 14) || (source == 1 && sink == 15))) {
			route = ESpeaker;
		} else {
			return EFalse;
		}
	}
	return EFalse;
}

void TMdaifPlayback::Detach() {
	NKern::FMWait(&TheMapLock);
	iAttached = EFalse;
	iSlot = -1;
	NKern::FMSignal(&TheMapLock);
}

void TMdaifPlayback::FinishPlaybackOpen(TInt aResult) {
	if (HasTone() && !MixesTone() && (aResult != KErrNone || iServer.iTone.Apply() != KErrNone))
		iServer.EndTone(ETrue);
	if (aResult != KErrNone) {
		iRate = 0;
		Detach();
		return;
	}
	iWaitingForGain = EFalse;
	iPrimingSpeaker = !iChannel && (iSlot == KMdaifMediaSlot || iSlot == KMdaifPrimarySlot) && !HasTone();
	iStarted = NKern::TickCount();
	iSubmitted = iStarted;
	iSilenceBlocks = 0;
	iConsecutiveSilence = 0;
	iWrites = 0;
}

TInt TMdaifPlayback::Start(const TIsiFrame& aRequest) {
	if (iOpening)
		return KErrInUse;
	const TUint8* data = aRequest.iData + EIsiData;
	TBool speaker = aRequest.iData[EIsiResource] == KResourcePlayback;
	if (speaker && iServer.iCapture.iOpen)
		return KErrInUse;
	if (!speaker && (iRoute == EMicrophone || iRoute == EPcmMicrophone))
		return KErrArgument;
	TBool receiver = !speaker && iRoute == EReceiver;
	TUint16 rate = GetUint16(data + 8);
	if (receiver && (GetUint16(data + 4) != 0 || rate != KMdaifRate8000))
		return KErrArgument;
	if (!receiver && (GetUint16(data + 4) != 1 || (rate != KMdaifRate48000 && rate != KMdaifRate44100)))
		return KErrArgument;
	TInt slot = GetUint16(data);
	if (slot == KMdaifSecondarySlot) {
		TMdaifPlayback& primary = iServer.iPrimary;
		if (iSlot >= 0 || primary.iSlot != KMdaifPrimarySlot || primary.iOpening || !primary.HasOwner())
			return KErrInUse;
		if (primary.iRate != KMdaifRate48000 || rate != KMdaifRate48000)
			return KErrNotSupported;
		if (iServer.iToneStream)
			return KErrInUse;
		TInt gains[5];
		iServer.iEqualizer.GetGains(gains);
		for (TInt i = 0; i < 5; ++i)
			if (gains[i] != 4096)
				return KErrInUse;
	} else if (slot == KMdaifPrimarySlot) {
		if (receiver || iServer.iPrimary.iSlot >= 0 || iServer.iSecondary.iSlot >= 0)
			return KErrInUse;
	} else if (slot != (receiver ? KMdaifVoiceSlot : KMdaifMediaSlot)) {
		return KErrArgument;
	}
	if (iSlot >= 0 && iSlot != slot)
		return KErrArgument;
	if (rate == KMdaifRate44100 && (iChannel || (iSlot < 0 && MixesTone())))
		return KErrInUse;
	if (Stop(slot) != KErrNone)
		return KErrArgument;
	NKern::FMWait(&TheMapLock);
	if (TheBuffers[slot]) {
		iSlot = slot;
		iAttached = ETrue;
	}
	NKern::FMSignal(&TheMapLock);
	if (iSlot < 0)
		return KErrArgument;
	iRequest = aRequest;
	TInt r = KErrNone;
	if (HasTone() && (receiver || !MixesTone())) {
		r = Pmb8876Dsp::ClosePlayback(iChannel);
		if (receiver || iServer.iDraining || r != KErrNone) {
			CancelRefill();
			iServer.EndTone(ETrue);
		}
	}
	if (slot == KMdaifSecondarySlot) {
		r = Pmb8876Dsp::OpenStereoOverlay();
	} else if (r == KErrNone && !MixesTone()) {
		r = receiver ? Pmb8876Dsp::OpenReceiver() : Pmb8876Dsp::OpenPlayback(iChannel, rate == KMdaifRate44100 ? 44100 : 48000);
	}
	iRate = rate;
	if (r == KRequestPending) {
		iOpening = EWaitingForOpen;
		if ((slot != KMdaifMediaSlot && slot != KMdaifPrimarySlot) || HasTone())
			return KRequestPending;
		// EAP waits for its leading silent buffers to play before starting the decoder.
		iOpening = EPrimingMedia;
		r = KErrNone;
	}
	FinishPlaybackOpen(r);
	return r;
}

void DMdaifServer::AudioOpened(TInt aResult) {
	DMdaifServer& server = *TheMdaifServer;
	TMdaifPlayback& stream = server.iPrimary;
	TBool priming = stream.iOpening == TMdaifPlayback::EPrimingMedia;
	stream.iOpening = TMdaifPlayback::EReady;
	if (stream.iSlot < 0) {
		if (server.iTone.IsDetached()) {
			if (aResult == KErrNone)
				Pmb8876Dsp::ClosePlayback();
			server.EndTone(EFalse);
			return;
		}
		if (aResult != KErrNone)
			server.EndTone(EFalse);
		server.FinishToneStart(stream.iRequest, aResult == KErrNone);
		return;
	}
	if (aResult == KErrNone && (!stream.HasOwner() || !IsiRouter::IsAttached(stream.iRequest))) {
		if (!priming)
			Pmb8876Dsp::ClosePlayback();
		aResult = KErrCancel;
	}
	if (priming) {
		if (stream.HasTone()) {
			TBool accepted = aResult == KErrNone && !server.iTone.IsDetached();
			server.FinishToneStart(server.iTone.iRequest, accepted);
			if (!accepted)
				server.EndTone(EFalse);
		}
		if (aResult != KErrNone) {
			if (stream.iPending)
				IsiRouter::NotIdentified(stream.iRequest);
			stream.Stop(stream.iSlot);
		}
		return;
	}
	stream.FinishPlaybackOpen(aResult);
	if (!ReplyStream(stream.iRequest, aResult == KErrNone) && aResult == KErrNone)
		stream.Stop(stream.iSlot);
}

static TInt16 PlanarToPcm16(TInt32 aSample) {
	return Max(-32768, Min(32767, aSample >> 8));
}

TBool TMdaifPlayback::Write(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (GetUint16(data) != iSlot || aRequest.iSenderSession != iRequest.iSenderSession)
		return EFalse;
	if (iOpening == EWaitingForOpen || iPending)
		return EFalse;
	if (GetUint16(data + 2))
		return EFalse;
	TBool receiver = iRate == KMdaifRate8000;
	if (GetUint16(data + 8) != (receiver ? 0 : 1))
		return EFalse;
	if (GetUint16(data + 10) != iRate)
		return EFalse;
	TUint32 position = GetUint16(data + 4);
	TInt blockBytes = receiver ? KMdaifReceiverBytes : KMdaifBlockBytes;
	TUint32 size = Mdaif::BufferSize(iSlot);
	if (position >= size || position % blockBytes)
		return EFalse;

	if (iSlot == KMdaifPrimarySlot) {
		if (position || aRequest.iLength != KIsiHeaderSize + 24)
			return EFalse;
		TInt tail = (iOffset + iWords) % KMdaifRingWords;
		DMdaifServer::TProfile& profile = iServer.iProfiles[tail / KSpeakerPrimeWords];
		if (data[13] & ~(KMdaifResetEq | KMdaifWidening))
			return EFalse;
		profile.iReset = data[13] & KMdaifResetEq;
		profile.iWidening = (data[13] & KMdaifWidening) != 0;
		for (TInt i = 0; i < 5; ++i) {
			TInt gain = GetUint16(data + 14 + i * 2);
			if (gain < 512 || gain > 16384)
				return EFalse;
			profile.iGains[i] = gain;
		}
	}
	TBool priming = iWords && NeedsPriming();
	if (!receiver) {
		NKern::FMWait(&TheMapLock);
		if (!iAttached) {
			NKern::FMSignal(&TheMapLock);
			return EFalse;
		}
		const TUint8* buffer = reinterpret_cast<const TUint8*>(TheBuffers[iSlot]) + BufferOffset(iSlot);
		TInt tail = (iOffset + iWords) % KMdaifRingWords;
		do {
			const TInt32* block = reinterpret_cast<const TInt32*>(buffer + iPosition);
			for (TInt i = 0; i < KMdaifChannelSamples; ++i) {
				iSamples[tail++] = PlanarToPcm16(block[i]);
				iSamples[tail++] = PlanarToPcm16(block[i + KMdaifChannelSamples]);
			}
			iWords += 2 * KMdaifChannelSamples;
			if (tail == KMdaifRingWords)
				tail = 0;
			iPosition += blockBytes;
			if (iPosition == size)
				iPosition = 0;
		} while (iPosition != position);
		NKern::FMSignal(&TheMapLock);
	}
	++iWrites;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize + 6);
	iPending = ETrue;
	CancelRefill();
	if (!priming)
		iSubmitted = NKern::TickCount();
	if (Pump() == KErrNone)
		return ETrue;
	Stop(iSlot);
	return EFalse;
}

void DMdaifServer::EndTone(TBool aNotify) {
	iNoteTimer.Cancel();
	iNoteDfc.Cancel();
	iTone.Stop(aNotify);
	iToneStream = NULL;
}

TInt DMdaifServer::StartNote() {
	if (!iTone.Next())
		return KErrEof;
	TInt r = iToneStream->iOpening ? KErrNone : iTone.Apply();
	TInt duration = iTone.DurationMs();
	if (r == KErrNone && duration > 0)
		r = iNoteTimer.OneShot(NKern::TimerTicks(duration), iNoteDfc);
	return r;
}

TInt DMdaifServer::SilenceTone() {
	TMdaifPlayback& stream = *iToneStream;
	TInt r = KErrNone;
	if (stream.iOpening == TMdaifPlayback::EPrimingMedia) {
		FinishToneStart(iTone.iRequest, EFalse);
		EndTone(EFalse);
	} else if (stream.iOpening && stream.iSlot < 0) {
		stream.iOpening = TMdaifPlayback::EReady;
		FinishToneStart(stream.iRequest, EFalse);
		EndTone(EFalse);
	} else if (!stream.iOpening && !iTone.UsesPcm() && !iDraining) {
		r = Pmb8876Dsp::SetTone(0, 0, 0);
	}
	if (stream.iSlot < 0) {
		stream.CancelRefill();
		TInt close = Pmb8876Dsp::ClosePlayback(stream.iChannel);
		if (r == KErrNone)
			r = close;
	}
	return r;
}

void DMdaifServer::AdvanceTone(TAny* aSelf) {
	DMdaifServer& server = *static_cast<DMdaifServer*>(aSelf);
	TBool detached = server.iTone.IsDetached();
	if (!detached && !server.iDraining) {
		TInt r = server.StartNote();
		if (r == KErrNone)
			return;
		if (r == KErrEof && server.iToneStream->iSlot < 0 && Pmb8876Dsp::SetTone(0, 0, 0) == KErrNone) {
			server.iDraining = ETrue;
			if (server.iNoteTimer.OneShot(NKern::TimerTicks(KToneDrainMs), server.iNoteDfc) == KErrNone)
				return;
		}
	}
	server.SilenceTone();
	server.EndTone(!detached);
}

void DMdaifServer::FinishToneStart(const TIsiFrame& aRequest, TBool aAccepted) {
	TBuf8<2> data;
	data.FillZ(2);
	if (aAccepted && iTone.UsesPcm()) {
		iToneStream->CancelRefill();
		iToneStream->iSubmitted = NKern::TickCount();
		iToneStream->iDfc.Enque();
	} else if (aAccepted && StartNote() != KErrNone) {
		SilenceTone();
		data[0] = 1;
		IsiRouter::Reply(aRequest, ETonePlayResp, data);
		EndTone(EFalse);
		return;
	}
	data[0] = aAccepted ? 0 : 1;
	IsiRouter::Reply(aRequest, ETonePlayResp, data);
}

void DMdaifServer::HandleTone(const TIsiFrame& aRequest) {
	TBuf8<2> data;
	data.FillZ(2);
	switch (aRequest.iData[EIsiMessage]) {
		case ESimbaToneVolume: {
			if (aRequest.iLength != KIsiHeaderSize + 2 || !iTone.IsOwner(aRequest) ||
				iTone.iRequest.iData[EIsiMessage] != ESimbaTonePlay || iDraining)
				return;
			TInt volume = aRequest.iData[EIsiData];
			if (volume > KSimbaToneMaxVolume)
				return;
			iTone.SetVolume(volume);
			if (!iTone.UsesPcm() && !iToneStream->iOpening && iTone.Apply() != KErrNone) {
				SilenceTone();
				EndTone(ETrue);
			}
			return;
		}
		case ESimbaTonePlay:
		case ETonePlayReq: {
			TMdaifPlayback& stream = iPrimary.iSlot < 0 && iSecondary.iSlot >= 0 ? iSecondary : iPrimary;
			TInt rateHz = stream.iRate == KMdaifRate44100 ? 44100 : 48000;
			TBool accepted = stream.iOpening != TMdaifPlayback::EWaitingForOpen &&
				stream.iRate != KMdaifRate8000 && iTone.Start(aRequest, rateHz);
			if (accepted) {
				iToneStream = &stream;
				iDraining = EFalse;
				if (stream.iOpening == TMdaifPlayback::EPrimingMedia)
					return;
			}
			if (accepted && stream.iSlot < 0) {
				TInt r = iTone.UsesPcm() ? Pmb8876Dsp::OpenPlayback() : Pmb8876Dsp::OpenTone();
				if (r == KRequestPending) {
					stream.iOpening = TMdaifPlayback::EWaitingForOpen;
					stream.iRequest = aRequest;
					return;
				}
				if (r != KErrNone) {
					EndTone(EFalse);
					accepted = EFalse;
				}
			}
			FinishToneStart(aRequest, accepted);
			return;
		}
		case EToneStopReq:
			if (aRequest.iLength != KIsiHeaderSize + 2)
				break;
			if (iTone.IsOwner(aRequest) && SilenceTone() != KErrNone)
				data[0] = 1;
			IsiRouter::Reply(aRequest, EToneStopResp, data);
			if (iTone.IsOwner(aRequest))
				EndTone(ETrue);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

void TMdaifPlayback::CancelRefill() {
	Pmb8876Dsp::NotifyPlayback(iChannel, NULL);
	iTimer.Cancel();
	iDfc.Cancel();
}

TInt TMdaifPlayback::WaitForBuffer() {
	TUint32 elapsed = NKern::TickCount() - iSubmitted;
	TUint32 timeout = NKern::TimerTicks(KMdaifTimeoutMs);
	if (elapsed >= timeout)
		return KErrTimedOut;
	TInt r = iTimer.OneShot(timeout - elapsed, iDfc);
	if (r == KErrNone)
		Pmb8876Dsp::NotifyPlayback(iChannel, &iDfc);
	return r;
}

void TMdaifPlayback::CompleteWrite() {
	iPending = EFalse;
	TPtrC8 response(iRequest.iData + EIsiData, 6);
	IsiRouter::Reply(iRequest, EMdaifWriteResp, response);
}

TInt TMdaifPlayback::PumpReceiver() {
	if (!Pmb8876Dsp::PlaybackReady(iChannel))
		return WaitForBuffer();
	if (!iPending) {
		TInt r = Pmb8876Dsp::WritePlayback(iChannel, NULL, 0);
		if (r != KErrNone)
			return r;
		++iSilenceBlocks;
		if (++iConsecutiveSilence == KReceiverDrainBlocks)
			return KErrNone;
		iSubmitted = NKern::TickCount();
		return WaitForBuffer();
	}

	NKern::FMWait(&TheMapLock);
	if (!iAttached) {
		NKern::FMSignal(&TheMapLock);
		return KErrCancel;
	}
	const TUint16* input = reinterpret_cast<const TUint16*>(TheBuffers[iSlot] + iSlot * KMdaifBufferSize + iPosition);
	TInt r = Pmb8876Dsp::PreparePlayback(iChannel, input, iReceiverMuted ? 0 : KDspReceiverWords);
	NKern::FMSignal(&TheMapLock);
	if (r != KErrNone)
		return r;
	iConsecutiveSilence = 0;
	iPosition = (iPosition + KMdaifReceiverBytes) % KMdaifVoiceBytes;
	r = Pmb8876Dsp::PublishPlayback(iChannel);
	if (r != KErrNone)
		return r;
	iSubmitted = NKern::TickCount();
	r = WaitForBuffer();
	if (r == KErrNone && iPosition == GetUint16(iRequest.iData + EIsiData + 4))
		CompleteWrite();
	return r;
}

TInt DMdaifServer::ProcessEffects(TMdaifPlayback& stream, TUint16* aBuffer, TInt aWords) {
	static const TInt KFlat[5] = { 4096, 4096, 4096, 4096, 4096 };
	TInt gains[5];
	TBool media = stream.iSlot == KMdaifPrimarySlot;
	TDspEqualizerBank bank = media ? EDspEq100Hz : EDspEq60Hz;
	if (media && stream.iOpening == TMdaifPlayback::EPrimingMedia)
		return KErrNone;
	if (media && aWords) {
		const TProfile& profile = iProfiles[stream.iOffset / KSpeakerPrimeWords];
		if (!stream.iChannel && stream.iOpening == TMdaifPlayback::EReady && iOutput == EDspStereoHeadset) {
			TInt r = Pmb8876Dsp::SetStereoWidening(profile.iWidening);
			if (r != KErrNone)
				return r;
		}
		if (profile.iReset && !(stream.iOffset % KSpeakerPrimeWords)) {
			if (iDspActive) {
				TInt r = Pmb8876Dsp::SetPlaybackEqualizer(KFlat, bank);
				if (r != KErrNone)
					return r;
				iDspActive = EFalse;
			}
			iEqualizer.Reset();
			iSoftwareHistory = EFalse;
		}
		iEqualizer.SetGains(profile.iGains);
	}
	iEqualizer.GetGains(gains);
	TBool enabled = EFalse;
	TBool changed = EFalse;
	for (TInt i = 0; i < 5; ++i) {
		if (gains[i] != 4096)
			enabled = ETrue;
		if (gains[i] != iDspGains[i])
			changed = ETrue;
	}
	if (!enabled)
		iSoftwareHistory = EFalse;
	if (!enabled && !iDspActive)
		return KErrNone;

	TBool useDsp = enabled && !stream.iChannel && !stream.MixesTone() && !iSoftwareOnly;
	if (useDsp && iDspActive && !changed)
		return KErrNone;
	if (useDsp || iDspActive) {
		TDspEqHistory history;
		if (enabled && !useDsp) {
			TInt r = Pmb8876Dsp::ReadEqHistory(history);
			if (r != KErrNone)
				return r;
			iEqualizer.LoadHistory(history.iPass, history.iLow);
		}
		const TInt (&levels)[5] = useDsp ? gains : KFlat;
		TInt r = Pmb8876Dsp::SetPlaybackEqualizer(levels, bank);
		if (r == KErrNotSupported && !iDspActive) {
			iSoftwareOnly = ETrue;
		} else {
			if (r != KErrNone)
				return r;
			if (useDsp && iSoftwareHistory) {
				iEqualizer.SaveHistory(history.iPass, history.iLow);
				r = Pmb8876Dsp::WriteEqHistory(history);
				if (r != KErrNone)
					return r;
				iSoftwareHistory = EFalse;
			}
			iDspActive = useDsp;
			if (useDsp) {
				memcpy(iDspGains, gains, sizeof(gains));
				return KErrNone;
			}
		}
	}
	iSoftwareHistory = enabled;
	iEqualizer.Process(aBuffer, aWords, stream.iRate == KMdaifRate44100, media);
	return KErrNone;
}

TBool TMdaifPlayback::NeedsPriming() const {
	if (iChannel || iSlot < 0)
		return iConsecutiveSilence;
	return iConsecutiveSilence || (!iOffset && iWrites <= 1 && iServer.iEqualizer.IsEnabled());
}

void TMdaifPlayback::PublishMediaPosition() {
	// RM-170 EAP advances by five per 240 stereo frames even at 44.1 kHz.
	const TInt KBlockWords = 2 * KMdaifChannelSamples;
	TInt blocks = iMediaWords / KBlockWords;
	iMediaWords %= KBlockWords;
	NKern::FMWait(&TheMapLock);
	TBool secondary = iSlot == KMdaifSecondarySlot;
	if (!secondary)
		TheMediaPosition += blocks * 5;
	for (TMdaifMapping* map = TheDirectories; map; map = map->iNext) {
		if (map->iBase == TheBuffers[KMdaifSecondarySlot]) {
			if (secondary && iAttached)
				map->iDirectory->iPosition += blocks * 5;
		} else if (!secondary) {
			map->iDirectory->iPosition = TheMediaPosition;
		}
	}
	NKern::FMSignal(&TheMapLock);
}

TInt TMdaifPlayback::PrimeSpeaker(TUint32 aTicks) {
	TInt r = iTimer.OneShot(aTicks, iDfc);
	if (r == KErrNone)
		CompleteWrite();
	return r;
}

TInt TMdaifPlayback::Pump() {
	if (iRate == KMdaifRate8000)
		return PumpReceiver();
	if (NeedsPriming() && iPending && iWords <= KSpeakerPrimeWords && !MixesTone()) {
		TUint32 elapsed = NKern::TickCount() - iSubmitted;
		TUint32 timeout = NKern::TimerTicks(KSpeakerPrimeMs);
		if (elapsed < timeout)
			return PrimeSpeaker(timeout - elapsed);
	}
	if (iWords >= KDspPcmWords || !iPending) {
		if (!Pmb8876Dsp::PlaybackReady(iChannel))
			return WaitForBuffer();

		if (iMediaWords >= 2 * KMdaifChannelSamples)
			PublishMediaPosition();
		TInt words = Min(iWords, KDspPcmWords);
		TUint16* buffer = iSamples + iOffset;
		if (iPrimingSpeaker) {
			TInt i = 0;
			while (i < words && !buffer[i])
				++i;
			if (i < words || iServer.iEqualizer.IsEnabled()) {
				if (Pmb8876Dsp::WaitForSpeakerGain(&iDfc)) {
					iWaitingForGain = ETrue;
					return KErrNone;
				}
				iPrimingSpeaker = i == words;
				iSubmitted = NKern::TickCount();
				if (iWaitingForGain) {
					iWaitingForGain = EFalse;
					if (iPending && iWords <= KSpeakerPrimeWords && !MixesTone())
						return PrimeSpeaker(NKern::TimerTicks(KSpeakerPrimeMs));
				}
			}
		}
		if (iSlot == KMdaifMediaSlot || iSlot == KMdaifPrimarySlot) {
			TInt result = iServer.ProcessEffects(*this, buffer, words);
			if (result == KErrInUse) {
				TUint32 timeout = NKern::TimerTicks(KMdaifTimeoutMs);
				if (NKern::TickCount() - iSubmitted >= timeout)
					return KErrTimedOut;
				return iTimer.OneShot(1, iDfc);
			}
			if (result != KErrNone)
				return result;
		}
		TInt output = words;
		if (MixesTone()) {
			output = KDspPcmWords;
			memclr(buffer + words, (output - words) * sizeof(TUint16));
			iServer.iTone.Mix(buffer, output);
			if (!iServer.iTone.IsActive()) {
				iServer.iToneStream = NULL;
				if (iSlot < 0)
					return KErrNone;
			}
		}
		TInt r = Pmb8876Dsp::WritePlayback(iChannel, buffer, output);
		if (r != KErrNone)
			return r;
		if (!output) {
			++iSilenceBlocks;
			++iConsecutiveSilence;
			return KErrNone;
		}

		iConsecutiveSilence = 0;
		iSubmitted = NKern::TickCount();
		if (iSlot == KMdaifMediaSlot || iSlot >= KMdaifBufferCount)
			iMediaWords += words;
		iWords -= words;
		iOffset += words;
		if (!iWords || iOffset == KMdaifRingWords)
			iOffset = 0;
		if (iWords >= KMdaifQueueWords || !iPending)
			return WaitForBuffer();
	}

	TInt refillMs = iRate == KMdaifRate44100 ? 8 : 7;
	TInt r = iWords >= KDspPcmWords ? WaitForBuffer() : iTimer.OneShot(NKern::TimerTicks(refillMs), iDfc);
	if (r == KErrNone && iPending)
		CompleteWrite();
	return r;
}

void TMdaifPlayback::Refill(TAny* aSelf) {
	TMdaifPlayback& stream = *static_cast<TMdaifPlayback*>(aSelf);
	stream.CancelRefill();
	if (stream.iSlot >= 0 && !stream.HasOwner()) {
		stream.Stop(stream.iSlot);
		return;
	}
	TInt r = stream.Pump();
	if (stream.iSlot < 0 && (r != KErrNone || !stream.HasTone())) {
		if (stream.HasTone())
			stream.iServer.EndTone(ETrue);
		Pmb8876Dsp::ClosePlayback(stream.iChannel);
		return;
	}
	if (r != KErrNone) {
		Kern::Printf("MDAIF playback failed %d at %d", r, stream.iOffset);
		if (stream.iPending)
			IsiRouter::NotIdentified(stream.iRequest);
		stream.Stop(stream.iSlot);
	}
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

void DMdaifServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiResource] == KResourceTone) {
		HandleTone(aRequest);
		return;
	}
	const TUint8* data = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TBuf8<6> reply;
	if (aRequest.iData[EIsiResource] == KResourcePlayback) {
		TBool profile = length == 24 && aRequest.iData[EIsiMessage] == EMdaifWriteReq &&
			GetUint16(data) == KMdaifPrimarySlot;
		if ((!profile && length != 14) || !IsiRouter::IsAttached(aRequest)) {
			IsiRouter::NotIdentified(aRequest);
			return;
		}
		TInt slot = GetUint16(data);
		if (slot != KMdaifPrimarySlot && slot != KMdaifSecondarySlot) {
			IsiRouter::NotIdentified(aRequest);
			return;
		}
		TBool useSecond = slot == KMdaifSecondarySlot || iSecondary.iSlot == slot ||
			(iPrimary.iSlot != slot && Pmb8876Dsp::IsMidiChannel(0));
		TMdaifPlayback& playback = useSecond ? iSecondary : iPrimary;
		TBool owner = playback.iSlot == slot && playback.iRequest.iSenderSession == aRequest.iSenderSession;
		TUint8 message = aRequest.iData[EIsiMessage];
		TBool start = message == EMdaifStreamReq && GetUint16(data + 2) == EMdaifStart;
		if (iSpeech && (message == EMdaifWriteReq || start)) {
			IsiRouter::Reply(aRequest, KPlaybackPreempted, KNullDesC8);
			return;
		}
		if (message == EMdaifStreamReq) {
			TInt operation = GetUint16(data + 2);
			TInt r = KErrArgument;
			if (operation == EMdaifStart) {
				r = playback.Start(aRequest);
				if (r == KRequestPending)
					return;
			} else if (operation == EMdaifStop && owner) {
				r = playback.Stop(slot);
			}
			if (!ReplyStream(aRequest, r == KErrNone) && operation == EMdaifStart && r == KErrNone)
				playback.Stop(slot);
			return;
		}
		if (message == EMdaifWriteReq && playback.iSlot < 0 && playback.iRequest.iSenderSession == aRequest.iSenderSession) {
			IsiRouter::Reply(aRequest, KPlaybackDisconnected, KNullDesC8);
			return;
		}
		if (message == EMdaifWriteReq && playback.Write(aRequest))
			return;
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	if (aRequest.iData[EIsiResource] == KResourceAmr) {
		TUint8 message = aRequest.iData[EIsiMessage];
		if (message == EAmrConfigReq && length == 10) {
			TUint rate = GetUint16(data + 2);
			reply.FillZ(2);
			if (GetUint16(data) == 2 && !GetUint16(data + 4) &&
				rate >= KAmrFirstMode && rate <= KAmrFirstMode + EDspAmr1220) {
				IsiRouter::Reply(aRequest, EAmrConfigResp, reply);
			} else {
				reply[1] = 1;
				IsiRouter::Reply(aRequest, EAmrConfigFail, reply);
			}
			return;
		}
		if (length == 6 && message == EAmrStartReq && iPrimary.iRoute == TMdaifPlayback::EMicrophone) {
			if (iCapture.Start(aRequest) == KErrNone)
				return;
		} else if (length == 6 && message == EAmrStopReq && iCapture.Stop(&aRequest) == KErrNone) {
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EAmrStopResp, reply);
			return;
		}
		IsiRouter::NotIdentified(aRequest);
		return;
	}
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
			if (slot >= KMdaifBufferCount && slot != KMdaifRecordingSlot)
				break;
			TBool privateMedia = iPrimary.iSlot == KMdaifPrimarySlot || iSecondary.iSlot == KMdaifPrimarySlot;
			if (slot == KMdaifMediaSlot && privateMedia)
				break;
			if (slot == KMdaifCaptureSlot || slot == KMdaifRecordingSlot) {
				TUint16 operation = GetUint16(data + 2);
				TInt r = KErrNotReady;
				if (operation == EMdaifStop) {
					r = iCapture.Stop(&aRequest);
				} else if (operation == EMdaifStart && (iPrimary.iRoute == TMdaifPlayback::EMicrophone ||
					iPrimary.iRoute == TMdaifPlayback::EPcmMicrophone)) {
					r = iCapture.Start(aRequest);
				}
				if (!ReplyStream(aRequest, r == KErrNone) && operation == EMdaifStart && r == KErrNone)
					iCapture.Stop();
				return;
			}
			TBool useSecond = Pmb8876Dsp::IsMidiChannel(0) || iSecondary.iSlot == slot ||
				(iPrimary.iSlot >= 0 && iPrimary.iSlot != slot);
			TMdaifPlayback& playback = useSecond ? iSecondary : iPrimary;
			TUint16 operation = GetUint16(data + 2);
			if (playback.iSlot == slot && playback.iRequest.iSenderSession != aRequest.iSenderSession) {
				ReplyStream(aRequest, EFalse);
				return;
			}
			TInt r;
			if (operation == EMdaifStop) {
				r = playback.Stop(slot);
			} else if (operation == EMdaifStart) {
				r = playback.Start(aRequest);
				if (r == KRequestPending)
					return;
			} else {
				break;
			}
			if (!ReplyStream(aRequest, r == KErrNone) && operation == EMdaifStart && r == KErrNone)
				playback.Stop(slot);
			return;
		}
		case EMdaifReadReq:
			if (length == 10 && iCapture.Read(aRequest, iPrimary.iRoute == TMdaifPlayback::EPcmMicrophone))
				return;
			break;
		case EMdaifWriteReq: {
			if (length != 14)
				break;
			TUint16 slot = GetUint16(data);
			TMdaifPlayback& playback = iSecondary.iSlot == slot ? iSecondary : iPrimary;
			if (slot < KMdaifBufferCount && playback.Write(aRequest))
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
		case EMdaifRoutesReq:
			if (iPrimary.iSlot == KMdaifVoiceSlot && iReceiverSession != aRequest.iSenderSession)
				break;
			if (!iPrimary.SetRoutes(data, length, iSecondary.iSlot >= 0 || iCapture.iOpen))
				break;
			reply.FillZ(2);
			iReceiverSession = iPrimary.iRoute == TMdaifPlayback::EReceiver ? aRequest.iSenderSession : 0;
			IsiRouter::Reply(aRequest, EMdaifRoutesResp, reply);
			return;
		case EMdaifGainReq:
			if (iPrimary.iSlot == KMdaifVoiceSlot && iReceiverSession != aRequest.iSenderSession)
				break;
			if (iPrimary.iRoute == TMdaifPlayback::EMicrophone || iPrimary.iRoute == TMdaifPlayback::EPcmMicrophone) {
				if (length != 26 || GetUint16(data + 8) != 5 || GetUint16(data + 10) != 0x4000 || GetUint16(data + 12) != 1)
					break;
			} else if (!iPrimary.SetReceiverGain(data, length)) {
				break;
			}
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifGainResp, reply);
			return;
		case EMdaifEffectsReq:
			if (iPrimary.iSlot == KMdaifPrimarySlot || iSecondary.iSlot == KMdaifPrimarySlot || !iEqualizer.Configure(data, length))
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifEffectsResp, reply);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt MdaifSetHandsetSpeech(TBool aActive) {
	DMdaifServer& server = *TheMdaifServer;
	if (aActive == server.iSpeech)
		return KErrNone;
	if (!aActive) {
		server.iSpeech = EFalse;
		return Pmb8876Dsp::CloseHandsetSpeech();
	}
	TInt r = server.DisconnectOutput(KPlaybackPreempted);
	if (r != KErrNone)
		return r;
	r = Pmb8876Dsp::OpenHandsetSpeech();
	server.iSpeech = r == KErrNone;
	return r;
}

void MdaifRoutesChanged(TDspMediaOutput aOutput, TDspCaptureInput aInput) {
	DMdaifServer& server = *TheMdaifServer;
	server.iOutput = aOutput;
	server.iCapture.SelectInput(aInput);
	server.DisconnectOutput(KPlaybackDisconnected);
	if (server.iSpeech) {
		TInt r = MdaifSetHandsetSpeech(EFalse);
		if (r == KErrNone)
			r = MdaifSetHandsetSpeech(ETrue);
		if (r != KErrNone)
			Kern::Printf("Speech route failed %d", r);
	}
}

TInt DMdaifServer::DisconnectOutput(TPlaybackInterruption aReason) {
	TInt tone = KErrNone;
	if (iToneStream) {
		tone = SilenceTone();
		EndTone(ETrue);
	}
	TInt secondary = iSecondary.DisconnectMedia(aReason);
	TInt primary = iPrimary.DisconnectMedia(aReason);
	if (tone != KErrNone)
		return tone;
	return secondary != KErrNone ? secondary : primary;
}

TInt MdaifStart() {
	TheMdaifServer = new DMdaifServer;
	if (TheMdaifServer == NULL)
		return KErrNoMemory;
	TInt r = Pmb8876Dsp::InitAudio(IsiRouter::DfcQ(), DMdaifServer::AudioOpened);
	if (r != KErrNone) {
		delete TheMdaifServer;
		TheMdaifServer = NULL;
		return r;
	}
	IsiRouter::Register(KResourceMdaif, TheMdaifServer);
	IsiRouter::Register(KResourcePlayback, TheMdaifServer);
	IsiRouter::Register(KResourceAmr, TheMdaifServer);
	IsiRouter::Register(KResourceTone, TheMdaifServer);
	return KErrNone;
}
