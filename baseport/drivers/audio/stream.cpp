#include <kernel/kern_priv.h>
#include <platform.h>
#include <audioengine.h>

const TInt KAmrQueueFrames = 24;
const TInt KCaptureBytes = KAudioCaptureSamples * sizeof(TInt16);
__ASSERT_COMPILE(KAmrQueueFrames * KAmrFrameMaxBytes <= KCaptureBytes);

class DAudioStream : public DLogicalChannel, public MPlaybackClient, public MCaptureClient, public MToneClient {
public:
	DAudioStream();
	~DAudioStream();
	TInt DoCreate(TInt aUnit, const TDesC8* aInfo, const TVersion& aVersion);
	void HandleMsg(TMessageBase* aMessage);
	virtual void PlaybackOpened(TInt aResult);
	virtual void PlaybackWritten();
	virtual void PlaybackAdvanced(TInt aBlocks);
	virtual void PlaybackStopped(TInt aReason);
	virtual TBool Captured(const TDesC8& aData);
	virtual void CaptureStopped(TInt aReason);
	virtual void ToneStarted(TInt aResult);
	virtual void ToneEnded();
private:
	TInt Control(TInt aFunction, TAny* aArgument);
	TInt StartRequest(TInt aRequest, const TAny* aArgument);
	TInt StartPlayback(const TAny* aSetup);
	TInt Write(const TAny* aEffects);
	TInt StartCapture(TInt aAmrMode);
	TInt ReadCapture(TAny* aTarget);
	TInt CopyCapture(TAny* aTarget, const TDesC8& aData) const;
	TInt PlayTone(const TAny* aSetup);
	TInt Stop();
	void Complete(TInt aResult);
	TBool IsBusy() const;
	DThread* iClient;
	DSharedIoBuffer* iBuffer;
	TRequestStatus* iStatus;
	TInt iStopReason;
	TPlaybackStream iPlayback;
	TCaptureStream iCapture;
	TToneStream iTone;
	TToneNote* iNotes;
	TAny* iTarget;
	TInt iQueueFrames;
	TInt iHead;
	TInt iQueued;
	TInt iFrameBytes;
	TUint8 iQueue[KCaptureBytes];
};

class DAudioStreamDevice : public DLogicalDevice {
public:
	TInt Install() {
		iVersion = TVersion(1, 0, 0);
		return SetName(&KAudioStreamDevice);
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Create(DLogicalChannelBase*& aChannel) {
		aChannel = new DAudioStream;
		return aChannel ? KErrNone : KErrNoMemory;
	}
};

DAudioStream::DAudioStream()
	: iClient(&Kern::CurrentThread()), iStopReason(KErrNotReady), iPlayback(*this), iCapture(*this),
	iTone(*this, EOwnVolume) {
	iClient->Open();
}

DAudioStream::~DAudioStream() {
	Kern::Free(iNotes);
	delete iBuffer;
	iClient->Close(NULL);
}

TInt DAudioStream::DoCreate(TInt /*aUnit*/, const TDesC8* /*aInfo*/, const TVersion& aVersion) {
	if (!Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Audio stream")))
		return KErrPermissionDenied;
	if (!iDevice->QueryVersionSupported(aVersion))
		return KErrNotSupported;
	TInt r = Audio::CheckRuntime();
	if (r == KErrNone)
		r = DSharedIoBuffer::New(iBuffer, Kern::RoundToPageSize(sizeof(TAudioStreamBuffer)), EMapAttrUserRw);
	if (r != KErrNone)
		return r;
	memclr(reinterpret_cast<TAny*>(iBuffer->iAddress), iBuffer->iSize);
	r = iBuffer->UserMap(&Kern::CurrentProcess());
	if (r != KErrNone)
		return r;
	SetDfcQ(AudioEngine::DfcQ());
	iMsgQ.Receive();
	return KErrNone;
}

void DAudioStream::HandleMsg(TMessageBase* aMessage) {
	TThreadMessage& msg = *static_cast<TThreadMessage*>(aMessage);
	TInt id = msg.iValue;
	if (id == TInt(ECloseMsg)) {
		Stop();
		msg.Complete(KErrNone, EFalse);
		return;
	}
	if (msg.Client() != iClient) {
		msg.Complete(KErrAccessDenied, ETrue);
		return;
	}
	if (id == KMaxTInt) {
		msg.Complete(Stop(), ETrue);
		return;
	}
	if (id >= 0) {
		msg.Complete(Control(id, msg.Ptr0()), ETrue);
		return;
	}
	TRequestStatus* status = static_cast<TRequestStatus*>(msg.Ptr0());
	if (iStatus) {
		Kern::RequestComplete(iClient, status, KErrInUse);
	} else {
		iStatus = status;
		TInt r = StartRequest(~id, msg.Ptr1());
		if (r != KRequestPending)
			Complete(r);
	}
	msg.Complete(KErrNone, ETrue);
}

TInt DAudioStream::Control(TInt aFunction, TAny* aArgument) {
	switch (aFunction) {
		case EAudioMapBuffer:
			return Kern::ThreadRawWrite(iClient, aArgument, &iBuffer->iUserAddress, sizeof(TLinAddr));
		case EAudioSetVolume:
			return iPlayback.SetVolume(reinterpret_cast<TInt>(aArgument));
		case EAudioSetToneVolume:
			return iTone.SetVolume(reinterpret_cast<TInt>(aArgument));
		case EAudioStartCapture:
			return StartCapture(reinterpret_cast<TInt>(aArgument));
		case EAudioStop:
			return Stop();
		default:
			return KErrNotSupported;
	}
}

// KRequestPending leaves the end of the request to a callback, which may have come already
TInt DAudioStream::StartRequest(TInt aRequest, const TAny* aArgument) {
	switch (aRequest) {
		case EAudioStartPlayback:
			return StartPlayback(aArgument);
		case EAudioWrite:
			return Write(aArgument);
		case EAudioReadCapture:
			return ReadCapture(const_cast<TAny*>(aArgument));
		case EAudioPlayTone:
			return PlayTone(aArgument);
		default:
			return KErrNotSupported;
	}
}

void DAudioStream::Complete(TInt aResult) {
	if (iStatus)
		Kern::RequestComplete(iClient, iStatus, aResult);
}

TBool DAudioStream::IsBusy() const {
	return iPlayback.IsOpen() || iCapture.IsOpen() || iTone.IsPlaying();
}

TInt DAudioStream::Stop() {
	TInt playback = iPlayback.Close();
	TInt capture = iCapture.Close();
	TInt tone = iTone.Stop();
	iStopReason = KErrNotReady;
	iQueued = 0;
	Complete(KErrCancel);
	if (playback != KErrNone)
		return playback;
	return capture != KErrNone ? capture : tone;
}

TInt DAudioStream::StartPlayback(const TAny* aSetup) {
	if (IsBusy())
		return KErrInUse;
	TPlaybackSetup setup;
	TInt r = Kern::ThreadRawRead(iClient, aSetup, &setup, sizeof(setup));
	if (r != KErrNone)
		return r;
	if (!setup.iOverlay) {
		r = iPlayback.SetVolume(setup.iVolume);
		if (r != KErrNone)
			return r;
	}
	return iPlayback.Open(setup.iOverlay ? EOverlayPlayback : EMixerPlayback, setup.iRateHz);
}

TInt DAudioStream::Write(const TAny* aEffects) {
	if (!iPlayback.IsOpen())
		return iStopReason;
	TPcmWrite write;
	TInt r = Kern::ThreadRawRead(iClient, aEffects, &write.iEffects, sizeof(write.iEffects));
	if (r != KErrNone)
		return r;
	write.iRing = reinterpret_cast<const TAudioStreamBuffer*>(iBuffer->iAddress)->iSamples;
	write.iRingBlocks = KPcmWriteBlocks;
	write.iFirstBlock = 0;
	write.iBlockCount = KPcmWriteBlocks;
	r = iPlayback.Write(write);
	return r == KErrNone ? KRequestPending : r;
}

void DAudioStream::PlaybackOpened(TInt aResult) {
	Complete(aResult);
}

void DAudioStream::PlaybackWritten() {
	Complete(KErrNone);
}

void DAudioStream::PlaybackAdvanced(TInt aBlocks) {
	reinterpret_cast<TAudioStreamBuffer*>(iBuffer->iAddress)->iPlayedBlocks += aBlocks;
}

void DAudioStream::PlaybackStopped(TInt aReason) {
	iStopReason = aReason;
	Complete(aReason);
}

TInt DAudioStream::StartCapture(TInt aAmrMode) {
	if (IsBusy())
		return KErrInUse;
	if (aAmrMode != KAudioCapturePcm && (aAmrMode < EAmr475 || aAmrMode > EAmr1220))
		return KErrArgument;
	TBool pcm = aAmrMode == KAudioCapturePcm;
	iQueueFrames = pcm ? 1 : KAmrQueueFrames;
	iHead = 0;
	iQueued = 0;
	return pcm ? iCapture.OpenPcm() : iCapture.OpenAmr(TAmrMode(aAmrMode));
}

TInt DAudioStream::CopyCapture(TAny* aTarget, const TDesC8& aData) const {
	return Kern::ThreadDesWrite(iClient, aTarget, aData, 0, KChunkShiftBy0, iClient);
}

TInt DAudioStream::ReadCapture(TAny* aTarget) {
	if (iQueued) {
		TPtrC8 frame(iQueue + iHead * iFrameBytes, iFrameBytes);
		iHead = (iHead + 1) % iQueueFrames;
		--iQueued;
		return CopyCapture(aTarget, frame);
	}
	if (!iCapture.IsOpen())
		return iStopReason;
	iTarget = aTarget;
	return KRequestPending;
}

// A slow reader loses old PCM blocks. An AMR capture has no gaps, so it ends when the queue is full.
TBool DAudioStream::Captured(const TDesC8& aData) {
	if (iStatus) {
		Complete(CopyCapture(iTarget, aData));
		return ETrue;
	}
	if (iQueued == iQueueFrames) {
		if (iQueueFrames != 1)
			return EFalse;
		iQueued = 0;
	}
	iFrameBytes = aData.Length();
	memcpy(iQueue + (iHead + iQueued) % iQueueFrames * iFrameBytes, aData.Ptr(), iFrameBytes);
	++iQueued;
	return ETrue;
}

void DAudioStream::CaptureStopped(TInt aReason) {
	iStopReason = aReason;
	Complete(aReason);
}

TInt DAudioStream::PlayTone(const TAny* aSetup) {
	if (IsBusy())
		return KErrInUse;
	TToneSetup setup;
	TInt r = Kern::ThreadRawRead(iClient, aSetup, &setup, sizeof(setup));
	if (r != KErrNone)
		return r;
	if (setup.iCount <= 0 || setup.iCount > KToneMaxNotes)
		return KErrArgument;
	Kern::Free(iNotes);
	iNotes = static_cast<TToneNote*>(Kern::Alloc(setup.iCount * sizeof(TToneNote)));
	if (!iNotes)
		return KErrNoMemory;
	r = Kern::ThreadRawRead(iClient, setup.iNotes, iNotes, setup.iCount * sizeof(TToneNote));
	if (r == KErrNone)
		r = iTone.Play(iNotes, setup.iCount, setup.iVolume);
	return r == KErrNone ? KRequestPending : r;
}

void DAudioStream::ToneStarted(TInt aResult) {
	if (aResult != KErrNone)
		Complete(aResult);
}

void DAudioStream::ToneEnded() {
	Complete(KErrNone);
}

DECLARE_STANDARD_LDD() {
	return new DAudioStreamDevice;
}
