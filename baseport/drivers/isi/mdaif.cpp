#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "isi.h"
#include "tone.h"
#include "split_history.h"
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
__ASSERT_COMPILE(TSplitHistory::KWords == KDspPcmWords);
__ASSERT_COMPILE(KMdaifRingWords % (2 * KMdaifChannelSamples) == 0);
__ASSERT_COMPILE(KMdaifVoiceBytes == 2 * KMdaifReceiverBytes);

class DMdaifServer;

class TMdaifPlayback {
public:
	TMdaifPlayback(DMdaifServer& aServer, TUint aChannel);
	friend class DMdaifServer;
	TInt Stop(TInt aSlot);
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
		EMicrophone
	};
	TInt iSlot;
	TRoute iRoute;
	TUint16 iRate;
	TBool iReceiverMuted;
	TBool iAttached;
	enum TOpenState { EReady, EWaitingForOpen, EPrimingMedia };
	TOpenState iOpening;
	TBool iPrimingSpeaker;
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
static TLinAddr TheBuffers[KMdaifBufferCount];
static TMdaifMapping* TheDirectories;
static TUint32 TheMediaPosition;

class TMdaifCapture {
public:
	TMdaifCapture() : iCheck(CheckOwner, this, IsiRouter::DfcQ(), 1), iReady(Ready, this, IsiRouter::DfcQ(), 1) {
	}
	TInt Start(const TIsiFrame& aRequest);
	TInt Stop(const TIsiFrame* aRequest = NULL);
	TBool Read(const TIsiFrame& aRequest);
	void Unmap(TLinAddr aBase);
	TDfc iCheck;
	TBool iOpen;
private:
	static void Ready(TAny* aSelf);
	static void CheckOwner(TAny* aSelf);
	TInt Arm();
	TBool Publish();
	TBool SendAmrFrame();
	TDfc iReady;
	NTimer iTimer;
	TLinAddr iBase;
	TBool iPending;
	TBool iAvailable;
	TUint iPosition;
	TInt16 iSamples[KDspCaptureSamples];
	TIsiFrame iRequest;
};

class DMdaifServer : public DBase, public MIsiServer {
public:
	DMdaifServer() : iPrimary(*this, 0), iSecondary(*this, 1), iNoteDfc(AdvanceTone, this, IsiRouter::DfcQ(), 1) {
	}
	virtual void SessionClosed(TUint aSession);
	virtual void HandleRequest(const TIsiFrame& aRequest);
	static void AudioOpened(TInt aResult);
	TMdaifCapture iCapture;
	TMdaifPlayback iPrimary;
	TMdaifPlayback iSecondary;
private:
	friend class TMdaifPlayback;
	TBool ConfigureEffects(const TUint8* aData, TInt aLength);
	TInt ProcessEffects(TUint16* aBuffer, TInt aWords);
	enum TFilter { EBypass, EPrimeSoftware, EInstall, EChange, ESplit, EDisable, EFallback, EInstalled, ESoftware };
	TFilter iFilter;
	TMdaifEqualizer iEqualizer;
	TSplitEq iFit;
	TSplitHistory iHistory;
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

TBool MdaifAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceTone)
		return Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Play tone"));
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
	if (aSlot < 0 || aSlot >= KMdaifBufferCount)
		return KErrArgument;
	NKern::FMWait(&TheMapLock);
	TInt r = KErrNone;
	if (TheBuffers[aSlot] && TheBuffers[aSlot] != aBase) {
		r = KErrInUse;
	} else {
		TheBuffers[aSlot] = aBase;
	}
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
	for (TInt i = 0; i < KMdaifBufferCount; ++i) {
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
		r = Pmb8876Dsp::OpenAmrCapture(TDspAmrMode(mode - KAmrFirstMode));
	} else {
		if (GetUint16(data + 8) != KMdaifRate8000 || GetUint16(data + 4))
			return KErrArgument;
		NKern::FMWait(&TheMapLock);
		iBase = TheBuffers[KMdaifCaptureSlot];
		TBool mapped = iBase != 0;
		NKern::FMSignal(&TheMapLock);
		if (!mapped)
			return KErrNotReady;
		r = Pmb8876Dsp::OpenCapture();
	}
	if (r != KErrNone)
		return r;
	iOpen = ETrue;
	iPosition = 0;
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
	if (iPending)
		IsiRouter::NotIdentified(iRequest);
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
	if (stream.iOpen && (!mapped || !IsiRouter::IsAttached(stream.iRequest)))
		stream.Stop();
}

TBool TMdaifCapture::Read(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (!iOpen || iPending || iRequest.iData[EIsiResource] != KResourceMdaif)
		return EFalse;
	if (aRequest.iSenderSession != iRequest.iSenderSession)
		return EFalse;
	if (GetUint16(data) != KMdaifCaptureSlot)
		return EFalse;
	if (GetUint16(data + 2) || GetUint16(data + 4) != iPosition)
		return EFalse;
	memcpy(iRequest.iData, aRequest.iData, KIsiHeaderSize);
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
	TUint8* ring = reinterpret_cast<TUint8*>(iBase) + KMdaifCaptureSlot * KMdaifBufferSize;
	memcpy(ring + iPosition, iSamples, sizeof(iSamples));
	NKern::FMSignal(&TheMapLock);
	iPosition = (iPosition + sizeof(iSamples)) % KMdaifBufferSize;
	iAvailable = EFalse;
	iPending = EFalse;
	TBuf8<10> reply;
	reply.FillZ(10);
	reply[1] = KMdaifCaptureSlot;
	PutUint32(&reply[2], iPosition);
	reply[9] = KMdaifRate8000;
	return IsiRouter::Reply(iRequest, EMdaifReadResp, reply);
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
		stream.Stop();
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
	if (!stream.HasOwner() || (stream.iOpening && !IsiRouter::IsAttached(stream.iRequest)))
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
	if (iSlot == KMdaifMediaSlot) {
		iServer.iEqualizer.Reset();
		iServer.iFilter = DMdaifServer::EBypass;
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
		if (source == 18 && sink == 5 && route == ENoRoute) {
			route = EMicrophone;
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
	if (iSlot == KMdaifMediaSlot && (iChannel || iRate == KMdaifRate44100))
		iServer.iFilter = DMdaifServer::ESoftware;
	iPrimingSpeaker = !iChannel && iSlot == KMdaifMediaSlot && !HasTone();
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
	if (iRoute == EMicrophone)
		return KErrArgument;
	TBool receiver = iRoute == EReceiver;
	TUint16 rate = GetUint16(data + 8);
	if (receiver && (GetUint16(data + 4) != 0 || rate != KMdaifRate8000))
		return KErrArgument;
	if (!receiver && (GetUint16(data + 4) != 1 || (rate != KMdaifRate48000 && rate != KMdaifRate44100)))
		return KErrArgument;
	TInt slot = GetUint16(data);
	if (slot != (receiver ? KMdaifVoiceSlot : KMdaifMediaSlot))
		return KErrArgument;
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
	TInt r = KErrNone;
	if (HasTone() && (receiver || !MixesTone())) {
		r = Pmb8876Dsp::ClosePlayback(iChannel);
		if (receiver || iServer.iDraining || r != KErrNone) {
			CancelRefill();
			iServer.EndTone(ETrue);
		}
	}
	if (r == KErrNone && !MixesTone())
		r = receiver ? Pmb8876Dsp::OpenReceiver() : Pmb8876Dsp::OpenPlayback(iChannel, rate == KMdaifRate44100 ? 44100 : 48000);
	iRate = rate;
	if (r == KRequestPending) {
		iOpening = EWaitingForOpen;
		iRequest = aRequest;
		if (slot != KMdaifMediaSlot || HasTone())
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
	ReplyStream(stream.iRequest, aResult == KErrNone);
}

static TInt16 PlanarToPcm16(TInt32 aSample) {
	return Max(-32768, Min(32767, aSample >> 8));
}

TBool TMdaifPlayback::Write(const TIsiFrame& aRequest) {
	const TUint8* data = aRequest.iData + EIsiData;
	if (GetUint16(data) != iSlot || iOpening == EWaitingForOpen || iPending)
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

	TBool priming = iWords && NeedsPriming();
	if (!receiver) {
		NKern::FMWait(&TheMapLock);
		if (!iAttached) {
			NKern::FMSignal(&TheMapLock);
			return EFalse;
		}
		const TUint8* buffer = reinterpret_cast<const TUint8*>(TheBuffers[iSlot]) + iSlot * KMdaifBufferSize;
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
	iRequest.iSenderSession = aRequest.iSenderSession;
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

TBool DMdaifServer::ConfigureEffects(const TUint8* aData, TInt aLength) {
	TMdaifEqualizer next = iEqualizer;
	if (!next.Configure(aData, aLength))
		return EFalse;
	TInt gains[5];
	next.GetGains(gains);
	TInt current[5];
	iEqualizer.GetGains(current);
	TInt band = 0;
	while (band < 5 && current[band] == gains[band])
		++band;
	if (band == 5)
		return ETrue;
	if (iFilter == ESplit) {
		iHistory.Restore(iEqualizer);
		iEqualizer.Configure(aData, aLength);
	} else {
		iEqualizer = next;
	}
	if (iFilter == ESoftware)
		return ETrue;
	TBool installed = iFilter != EBypass && iFilter != EPrimeSoftware && iFilter != EInstall;
	TBool onGrid = ETrue;
	TBool enabled = EFalse;
	for (TInt i = 0; i < 5; ++i) {
		if (gains[i] % 1024)
			onGrid = EFalse;
		if (gains[i] != 4096)
			enabled = ETrue;
	}
	if (enabled && onGrid && iFit.Fit(gains) == KErrNone) {
		iFilter = installed ? EChange : EInstall;
	} else if (installed) {
		iFilter = EDisable;
	} else {
		iFilter = enabled ? EPrimeSoftware : EBypass;
	}
	return ETrue;
}

TInt DMdaifServer::ProcessEffects(TUint16* aBuffer, TInt aWords) {
	if (iFilter == EBypass || iFilter == EPrimeSoftware)
		iFilter = ESoftware;
	if (iFilter == EInstall || iFilter == EChange || iFilter == ESplit) {
		TBool split = aWords == KDspPcmWords && !iPrimary.MixesTone();
		for (TInt i = 0; split && i < aWords; ++i)
			split = Abs(TInt(TInt16(aBuffer[i]))) <= 12288;
		if (iFilter == EInstall) {
			TInt r = split ? Pmb8876Dsp::SetPlaybackFilter(&iFit.iWords, ETrue) : KErrNotSupported;
			if (r != KErrNone && r != KErrNotSupported)
				return r;
			iFilter = r == KErrNone ? ESplit : ESoftware;
		} else if (iFilter == EChange) {
			TMdaifEqualizer next = iEqualizer;
			if (split && iHistory.PrepareTransition(next, iFit, aBuffer)) {
				TInt r = Pmb8876Dsp::SetPlaybackFilter(&iFit.iWords, ETrue);
				if (r != KErrNone)
					return r;
				iHistory.CommitTransition(iEqualizer, aBuffer);
				iEqualizer = next;
				iFilter = ESplit;
				return KErrNone;
			}
			iFilter = EFallback;
		} else if (!split) {
			iHistory.Restore(iEqualizer);
			iFilter = EFallback;
		}
	}
	if (iFilter == EDisable || iFilter == EFallback) {
		TBool delayed = iFilter == EFallback;
		TInt r = Pmb8876Dsp::SetPlaybackFilter(NULL, delayed);
		if (r != KErrNone)
			return r;
		iFilter = EInstalled;
	}
	if (iFilter == ESplit)
		iHistory.Process(iEqualizer, iFit, aBuffer);
	else
		iEqualizer.Process(aBuffer, aWords, iPrimary.iRate == KMdaifRate44100);
	return KErrNone;
}

TBool TMdaifPlayback::NeedsPriming() const {
	if (iChannel || iSlot < 0)
		return iConsecutiveSilence;
	return iConsecutiveSilence || iServer.iFilter == DMdaifServer::EInstall || iServer.iFilter == DMdaifServer::EPrimeSoftware;
}

void TMdaifPlayback::PublishMediaPosition() {
	// RM-170 EAP advances by five per 240 stereo frames even at 44.1 kHz.
	const TInt KBlockWords = 2 * KMdaifChannelSamples;
	TInt blocks = iMediaWords / KBlockWords;
	iMediaWords %= KBlockWords;
	NKern::FMWait(&TheMapLock);
	TheMediaPosition += blocks * 5;
	for (TMdaifMapping* map = TheDirectories; map; map = map->iNext)
		map->iDirectory->iPosition = TheMediaPosition;
	NKern::FMSignal(&TheMapLock);
}

TInt TMdaifPlayback::Pump() {
	if (iRate == KMdaifRate8000)
		return PumpReceiver();
	if (NeedsPriming() && iPending && iWords <= KSpeakerPrimeWords && !MixesTone()) {
		TUint32 elapsed = NKern::TickCount() - iSubmitted;
		TUint32 timeout = NKern::TimerTicks(KSpeakerPrimeMs);
		if (elapsed < timeout) {
			TInt r = iTimer.OneShot(timeout - elapsed, iDfc);
			if (r == KErrNone)
				CompleteWrite();
			return r;
		}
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
			if (i < words || iServer.iFilter == DMdaifServer::EInstall) {
				if (Pmb8876Dsp::WaitForSpeakerGain(&iDfc))
					return KErrNone;
				iPrimingSpeaker = i == words;
				iSubmitted = NKern::TickCount();
			}
		}
		if (iSlot == KMdaifMediaSlot) {
			TInt result = iServer.ProcessEffects(buffer, words);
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
		if (iSlot == KMdaifMediaSlot)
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
			if (slot >= KMdaifBufferCount)
				break;
			if (slot == KMdaifCaptureSlot) {
				TUint16 operation = GetUint16(data + 2);
				TInt r = KErrNotReady;
				if (operation == EMdaifStop) {
					r = iCapture.Stop(&aRequest);
				} else if (operation == EMdaifStart && iPrimary.iRoute == TMdaifPlayback::EMicrophone) {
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
			ReplyStream(aRequest, r == KErrNone);
			return;
		}
		case EMdaifReadReq:
			if (length == 10 && iCapture.Read(aRequest))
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
			if (!iPrimary.SetRoutes(data, length, iSecondary.iSlot >= 0 || iCapture.iOpen))
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifRoutesResp, reply);
			return;
		case EMdaifGainReq:
			if (iPrimary.iRoute == TMdaifPlayback::EMicrophone) {
				if (length != 26 || GetUint16(data + 8) != 5 || GetUint16(data + 10) != 0x4000 || GetUint16(data + 12) != 1)
					break;
			} else if (!iPrimary.SetReceiverGain(data, length)) {
				break;
			}
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifGainResp, reply);
			return;
		case EMdaifEffectsReq:
			if (!ConfigureEffects(data, length))
				break;
			reply.FillZ(2);
			IsiRouter::Reply(aRequest, EMdaifEffectsResp, reply);
			return;
	}
	IsiRouter::NotIdentified(aRequest);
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
	IsiRouter::Register(KResourceAmr, TheMdaifServer);
	IsiRouter::Register(KResourceTone, TheMdaifServer);
	return KErrNone;
}
