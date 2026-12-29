#include <e32base.h>
#include "playback.h"
#include "audio_decoder.h"
#include "capture.h"
#include "tone_job.h"

class CMMFAudioServer;

struct TDevSoundStart {
	TProcessId iClient;
	CMMFAudioServer* iParent;
	RServer2* iHandle;
};

__ASSERT_COMPILE(_FOFF(TDevSoundStart, iHandle) == 12);

struct TFormat {
	TInt iRate;
	TInt iEncoding;
	TInt iChannels;
	TInt iBufferSize;
};

struct TDevSoundSettings {
	TInt iState;
	TUint32 iDeviceUid;
	TUint32 iFourCC;
	TFormat iCapabilities;
	TFormat iConfig;
	TInt iMaxVolume;
	TInt iVolume;
	TInt iGainFields[2];
	TInt iLeft;
	TInt iRight;
	TInt iFrequency;
	TInt iSecond;
	TInt iRepeats;
	TInt64 iDuration;
	TDtmfLengths iLengths;
	TInt iReserved2;
};

__ASSERT_COMPILE(sizeof(TDevSoundSettings) == 104);

enum TDevSoundRequest {
	EInitialize = 0,
	EInitializeUid,
	EInitializeFourCC = 3,
	ECapabilities = 4,
	EConfig,
	ESetConfig,
	EMaxVolume,
	EVolume = 8,
	ESetVolume = 9,
	EPlayBalance = 13,
	ESetPlayBalance,
	EInitializeEvent = 17,
	ECancelInitialize,
	EBufferEvent,
	ECancelBuffer,
	EFinishedEvent,
	ECancelFinished,
	EMessageEvent,
	ECancelMessage,
	EPlayInit,
	ERecordInit,
	EPlayData,
	ERecordData,
	EStop = 29,
	EPausePlayback,
	EPlayTone,
	EPlayDual,
	EPlayDigits,
	EPlaySequence = 35,
	ESetLengths = 37,
	EInputTypeCount = 39,
	EOutputTypeCount,
	EDataTypes,
	ESamplesRecorded = 43,
	ESamplesPlayed,
	ESetRepeats,
	ESetPriority,
	EApplyEffect = 52,
	EReleaseEffect,
	EGetEffect,
	EObserveEffect,
	ECancelEffect
};

enum TDevSoundMode { KPlayback = 1, KTonePlaying = 2, KRecording = 3 };
const TUint32 KControlHwDevice = 0x10206593;
const TUint32 KAmr = 0x524d4120;
const TUint32 KPcm16 = 0x36315020;
const TUint32 KMp3 = 0x33504d20;
const TUint32 KInputTypes[] = { KPcm16, KMp3, KAmr };
const TUint32 KOutputTypes[] = { KPcm16, KAmr };

class CMMFDevSoundServer : public CServer2 {
public:
	EXPORT_C static TInt StartThread(TAny* aData);
	EXPORT_C static CMMFDevSoundServer* NewL(CMMFAudioServer* aParent, TProcessId& aClient);
	~CMMFDevSoundServer();
	void Disconnect();
private:
	CMMFDevSoundServer(TProcessId aClient);
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const;
	static TInt Shutdown(TAny* aServer);
	TProcessId iClient;
	CPeriodic* iShutdown;
	mutable TInt iSessions;
};

struct TPrioritySettings {
	TInt iPriority;
	TInt iPreference;
	TInt iState;
	TInt iReserved;
};

class CDevSoundSession;

class CPlaybackRequest;

class CDrainRequest : public CActive {
public:
	explicit CDrainRequest(CPlaybackRequest& aPlayback);
	void Start();
private:
	void DoCancel();
	void RunL();
	CPlaybackRequest& iPlayback;
};

const TUint32 KDevSound = 0x10207aba;
const TUint32 KBuilder = 0x10200017;
const TUint32 KSpeechEncoder = 0x10207ab2;
const TInt KBuilderHandle = 1;
const TInt KEncoderHandle = 2;
const TUint32 KStereoWidening = 0x10203836;
const TUint32 KEqualizer = 0x1020382a;

struct TEffectHeader {
	TBool iEnabled;
	TInt8 iEnforced;
	TBool iUpdateRights;
};

struct TRoomSettings {
	TEffectHeader iHeader;
	TReverb iRoom;
};

__ASSERT_COMPILE(sizeof(TRoomSettings) == 112);

struct TEffectSettings {
	TBool iEnabled;
	TInt8 iEnforced;
	TBool iUpdateRights;
	union {
		struct TRange {
			TInt iMinimum;
			TInt iMaximum;
		} iRange;
		struct TWidth {
			TUint8 iLevel;
			TBool iContinuous;
		} iWidth;
	} iParameters;
};

struct TBandSettings {
	TUint8 iId;
	TInt iLevel;
	TInt iWidth;
	TInt iCenter;
	TInt iCrossover;
};

__ASSERT_COMPILE(sizeof(TEffectSettings) == 20);
__ASSERT_COMPILE(sizeof(TBandSettings) == 20);
const TInt KAmrRates[] = { 4750, 5150, 5900, 6700, 7400, 7950, 10200, 12200 };
const TInt KRateCount = sizeof(KAmrRates) / sizeof(KAmrRates[0]);

struct TCaptureDelay {
	TInt iPreference;
	TInt iDelayUs;
};

// The video recorder of S60 (CAMCMEDIARECORDER.DLL) drops the picture of its first 330 ms
const TCaptureDelay KCaptureDelays[] = {
	{ 0x00950001, 330000 }
};

struct TDestination {
	TUint32 iUid;
	TInt iHandle;
	TInt iReserved[3];
};

struct TPolicyEvent {
	TLinAddr iVtable;
	TInt iType;
	TInt iId;
};

class MPolicyObserver {
public:
	virtual void PolicyEvent(const TPolicyEvent& aEvent) = 0;
	virtual void PolicyRequest(TInt aAction, TInt aId) = 0;
};

struct TPolicyClient {
	TUint32 iWords[12];
};

class CPlaybackRequest : public CActive, private MPolicyObserver {
	friend class CDrainRequest;
	friend class CDevSoundSession;
public:
	explicit CPlaybackRequest(CDevSoundSession& aSession);
	~CPlaybackRequest();
	void StartL(TInt aRate, TProcessId aClient);
	void PolicyEvent(const TPolicyEvent& aEvent);
	void PolicyRequest(TInt aAction, TInt aId);
	void SubmitL(const RMessage2& aMessage);
	void RequestBufferL(RMessage2& aMessage);
	TInt SamplesPlayed();
	void SetPausedL(TBool aPaused);
	void SetGainL(TInt aVolume, TInt aLeft);
private:
	void DoCancel();
	void RunL();
	CDevSoundSession& iSession;
	RPlayback iMixer;
	CToneJob* iTone;
	CAudioDecoder* iDecoder;
	void DecodeL();
	TInt RunError(TInt aError);
	CDrainRequest iDrain;
	void Finish(TInt aError);
	RChunk iChunk;
	TPtrC8 iSamples;
	TInt iBytes;
	TBool iShared;
	TBool iOutstanding;
	TInt iFinalPosition;
	RLibrary iLibrary;
	TPolicyClient iPolicy;
	TInt iPolicyId;
	TInt iRate;
	enum TState { ERequesting, EReserved, EPlaying, EFinished };
	TState iState;
	TPolicyEvent* iMessage;
	RLibrary iMessages;
	void SendPolicyL(TInt aType);
	static TInt ReleasePolicy(TAny* aSelf);
	CAsyncCallBack iRelease;
	TBool iConnected;
};

static void FillSettings(TEffectSettings& aSettings, const TMediaEffect& aState, TBool aWidening) {
	aSettings.iEnabled = aState.iEnabled;
	aSettings.iUpdateRights = aState.iWritable;
	if (aWidening) {
		aSettings.iParameters.iWidth.iLevel = aState.iWidth;
		aSettings.iParameters.iWidth.iContinuous = EFalse;
	} else {
		aSettings.iParameters.iRange.iMinimum = -1200;
		aSettings.iParameters.iRange.iMaximum = 1200;
	}
}

static void FillBand(TBandSettings& aBand, TInt aIndex, TInt aLevel) {
	static const TInt centers[] = { 100, 450, 1100, 2500, 8000 };
	static const TInt edges[] = { 0, 220, 630, 1700, 4700, 24000 };
	aBand.iId = aIndex + 1;
	aBand.iLevel = aLevel;
	aBand.iCenter = centers[aIndex];
	aBand.iWidth = edges[aIndex + 1] - edges[aIndex];
	aBand.iCrossover = edges[aIndex + 1];
}

class CMediaEffect : public CActive {
public:
	explicit CMediaEffect(TEffectType aType) : CActive(EPriorityStandard), iType(aType) {
		CActiveScheduler::Add(this);
	}
	~CMediaEffect() {
		Cancel();
		iMixer.Close();
	}
	void ObserveL(const RMessage2& aMessage) {
		if (IsActive())
			User::Leave(KErrInUse);
		iObserve = aMessage;
		iMixer.WatchMediaEffect(iChange, iStatus);
		SetActive();
	}
	RPlayback iMixer;
private:
	// RM-170 DevSoundEffectCI F821FE34 reads the event mask at 24 and bands at 32.
	struct TNotification {
		TEffectSettings iSettings;
		TUint32 iReserved;
		TUint64 iEvents;
		TBandSettings iBands[5];
		TUint32 iPadding;
	};
	__ASSERT_COMPILE(sizeof(TNotification) == 136);
	void DoCancel() {
		iMixer.CancelMediaEffect();
		iObserve.Complete(KErrCancel);
	}
	void RunL() {
		TInt error = iStatus.Int();
		if (!error) {
			TPckgBuf<TNotification> packet;
			packet.FillZ();
			const TEffectChange& change = iChange();
			const TMediaEffect& state = change.iState;
			FillSettings(packet().iSettings, state, iType == EWidening);
			TUint mask = change.iParameters << 20;
			if (change.iEnabledChanged)
				mask |= state.iEnabled ? 1 : 2;
			if (change.iRightsChanged)
				mask |= state.iWritable ? 32 : 16;
			packet().iEvents = mask;
			if (iType == EReverb || iType == EBassBoost) {
				TEffectHeader header = {};
				header.iEnabled = state.iEnabled;
				header.iUpdateRights = state.iWritable;
				packet.Zero();
				packet.Append(TPckgC<TEffectHeader>(header));
				if (iType == EReverb)
					packet.Append(TPckgC<TReverb>(state.iRoom));
				else
					packet.AppendFill(0, 4);
				TUint64 events = mask;
				packet.Append(TPckgC<TUint64>(events));
			} else if (iType == EWidening) {
				packet.SetLength(_FOFF(TNotification, iBands));
			} else {
				for (TInt i = 0; i < 5; ++i)
					FillBand(packet().iBands[i], i, state.iLevel[i]);
			}
			error = iObserve.Write(3, packet);
		}
		iObserve.Complete(error);
	}
	TEffectType iType;
	TPckgBuf<TEffectChange> iChange;
	RMessage2 iObserve;
};

class CDevSoundSession : public CSession2 {
	friend class CPlaybackRequest;
public:
	explicit CDevSoundSession(TProcessId aClient) : iClient(aClient) {}
	~CDevSoundSession();
	void PlaybackComplete(TInt aError);
private:
	void ServiceL(const RMessage2& aMessage);
	void InitializeL(const RMessage2& aMessage);
	void PlayL(const RMessage2& aMessage);
	void ReleaseFinishedPlayback();
	TDtmfLengths iLengths;
	TInt iRepeats;
	TInt64 iSilence;
	TBool iToneMode;
	TProcessId iClient;
	CPlaybackRequest* iPlayback;
	CCapture* iCapture;
	TBool iRecording;
	TInt iAmrMode;
	TInt iEncoders;
	CMediaEffect* iEffects[EEffectCount];
	void EffectL(const RMessage2& aMessage);
	void CloseEffects();
	void CustomCommandL(const TDestination& aTarget, const RMessage2& aMessage);
	TInt iPlayError;
	TBool iPaused;
	void SubscribeL(const RMessage2& aMessage);
	void Stop();
	void CancelEvent(TInt aSlot);
	enum TEventSlot { EInitSlot, EBufferSlot, EFinishedSlot, EMessageSlot, ESlotCount };
	RMessage2 iEvents[ESlotCount];
	TFormat iFormat;
	TPrioritySettings iPriority;
	TPtrC8 iTypes;
	TBool iInitialized;
	TBool iMp3;
	TBool iAmrPlayback;

	TInt iVolume;
	TInt iLeft;
};

CMMFDevSoundServer::CMMFDevSoundServer(TProcessId aClient) :
	CServer2(EPriorityStandard, EGlobalSharableSessions), iClient(aClient) {
}

EXPORT_C CMMFDevSoundServer* CMMFDevSoundServer::NewL(CMMFAudioServer*, TProcessId& aClient) {
	CMMFDevSoundServer* server = new (ELeave) CMMFDevSoundServer(aClient);
	CleanupStack::PushL(server);
	server->iShutdown = CPeriodic::NewL(EPriorityLow);
	server->StartL(KNullDesC);
	server->iShutdown->Start(5000000, 5000000, TCallBack(Shutdown, server));
	CleanupStack::Pop(server);
	return server;
}

CMMFDevSoundServer::~CMMFDevSoundServer() {
	delete iShutdown;
}

TInt CMMFDevSoundServer::Shutdown(TAny*) {
	CActiveScheduler::Stop();
	return 0;
}

void CMMFDevSoundServer::Disconnect() {
	if (--iSessions == 0)
		iShutdown->Start(1, 1, TCallBack(Shutdown, this));
}

CSession2* CMMFDevSoundServer::NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const {
	if (!User::QueryVersionSupported(TVersion(8, 0, 1), aVersion))
		User::Leave(KErrNotSupported);

	RThread thread;
	aMessage.ClientL(thread);
	CleanupClosePushL(thread);
	RProcess process;
	User::LeaveIfError(thread.Process(process));
	TProcessId id = process.Id();
	process.Close();
	CleanupStack::PopAndDestroy(&thread);
	if (id != iClient && id != RProcess().Id())
		User::Leave(KErrPermissionDenied);

	CDevSoundSession* session = new (ELeave) CDevSoundSession(iClient);
	iShutdown->Cancel();
	++iSessions;
	return session;
}

EXPORT_C TInt CMMFDevSoundServer::StartThread(TAny* aData) {
	TDevSoundStart& start = *static_cast<TDevSoundStart*>(aData);
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup) {
		RThread::Rendezvous(KErrNoMemory);
		return KErrNoMemory;
	}
	CActiveScheduler scheduler;
	CActiveScheduler::Install(&scheduler);
	CMMFDevSoundServer* server = NULL;
	TRAPD(error, server = NewL(start.iParent, start.iClient));
	if (server)
		*start.iHandle = server->Server();
	RThread::Rendezvous(error);
	if (server) {
		CActiveScheduler::Start();
		delete server;
	}
	CActiveScheduler::Install(NULL);
	delete cleanup;
	return error;
}

CDrainRequest::CDrainRequest(CPlaybackRequest& aPlayback) :
	CActive(EPriorityStandard), iPlayback(aPlayback) {
	CActiveScheduler::Add(this);
}

void CDrainRequest::Start() {
	iPlayback.iMixer.WaitForDrain(iStatus);
	SetActive();
}

void CDrainRequest::DoCancel() {
	iPlayback.iMixer.Stop();
}

void CDrainRequest::RunL() {
	iPlayback.Finish(iStatus.Int());
}

CPlaybackRequest::CPlaybackRequest(CDevSoundSession& aSession) :
	CActive(EPriorityStandard), iSession(aSession), iDrain(*this), iRelease(TCallBack(ReleasePolicy, this), EPriorityStandard) {
	CActiveScheduler::Add(this);
}

CPlaybackRequest::~CPlaybackRequest() {
	Cancel();
	iDrain.Cancel();
	iMixer.Close();
	iChunk.Close();
	delete iDecoder;
	delete iTone;
	iRelease.Cancel();
	ReleasePolicy(this);
}

void CPlaybackRequest::SendPolicyL(TInt aType) {
	typedef void (*TSend)(TPolicyClient*, TPolicyEvent*);
	iMessage->iType = aType;
	reinterpret_cast<TSend>(iLibrary.Lookup(9))(&iPolicy, iMessage);
}

TInt CPlaybackRequest::ReleasePolicy(TAny* aSelf) {
	CPlaybackRequest& self = *static_cast<CPlaybackRequest*>(aSelf);
	if (self.iMessage) {
		TRAP_IGNORE(self.SendPolicyL(4));
		self.iMessage = NULL;
	}
	if (self.iConnected) {
		typedef void (*TClose)(TPolicyClient*);
		reinterpret_cast<TClose>(self.iLibrary.Lookup(8))(&self.iPolicy);
		self.iConnected = EFalse;
	}
	self.iMessages.Close();
	self.iLibrary.Close();
	return KErrNone;
}

void CPlaybackRequest::StartL(TInt aRate, TProcessId aClient) {
	iRate = aRate;
	if (iSession.iMp3 || iSession.iAmrPlayback) {
		iDecoder = new (ELeave) CAudioDecoder;
		iDecoder->OpenL(iSession.iMp3 ? CAudioDecoder::EMp3 : CAudioDecoder::EAmr, aRate);
	}
	iBytes = iSession.iFormat.iBufferSize;
	User::LeaveIfError(iLibrary.Load(_L("AudioPolicyClient.dll")));
	User::LeaveIfError(iMessages.Load(_L("AudioPolicyApiMsgs.dll")));
	typedef void (*TConstruct)(TPolicyClient*);
	typedef TInt (*TConnect)(TPolicyClient*, MPolicyObserver*);
	typedef TInt (*TRequest)(TPolicyClient*, TProcessId, TInt, TInt, const RArray<TUid>&);
	TConnect connect = reinterpret_cast<TConnect>(iLibrary.Lookup(7));
	TRequest request = reinterpret_cast<TRequest>(iLibrary.Lookup(10));
	if (!connect || !request || !iLibrary.Lookup(8) || !iLibrary.Lookup(4) ||
		!iLibrary.Lookup(1) || !iLibrary.Lookup(9) || !iLibrary.Lookup(11)) {
		User::Leave(KErrNotSupported);
	}
	reinterpret_cast<TConstruct>(iLibrary.Lookup(11))(&iPolicy);
	User::LeaveIfError(connect(&iPolicy, this));
	iConnected = ETrue;
	RArray<TUid> types;
	CleanupClosePushL(types);
	types.AppendL(TUid::Uid(-1));
	iPolicyId = request(&iPolicy, aClient, 0, 0, types);
	CleanupStack::PopAndDestroy(&types);
	User::LeaveIfError(iPolicyId);
	typedef TPolicyEvent* (*TMessage)(TPolicyClient*);
	TPolicyEvent* message = reinterpret_cast<TMessage>(iLibrary.Lookup(1))(&iPolicy);
	message->iId = iPolicyId;
	typedef void (*TSet)(TPolicyEvent*, TInt);
	typedef void (*TBalance)(TPolicyEvent*, TInt, TInt);
	const TInt fields[][2] = {
		{ 4, TInt16(iSession.iPriority.iPriority) }, { 20, iSession.iPriority.iPreference },
		{ 33, 1 }, { 35, iSession.iVolume }, { 21, 1 }, { 10, 1 }, { 8, 1 }, { 32, 0x1020659d }
	};
	for (TInt i = 0; i < TInt(sizeof(fields) / sizeof(fields[0])); ++i) {
		TSet set = reinterpret_cast<TSet>(iMessages.Lookup(fields[i][0]));
		if (!set)
			User::Leave(KErrNotSupported);
		set(message, fields[i][1]);
	}
	TBalance play = reinterpret_cast<TBalance>(iMessages.Lookup(23));
	TBalance record = reinterpret_cast<TBalance>(iMessages.Lookup(26));
	if (!play || !record)
		User::Leave(KErrNotSupported);
	play(message, iSession.iLeft, 100 - iSession.iLeft);
	record(message, 50, 50);
	iMessage = message;
	SendPolicyL(1);
}

void CPlaybackRequest::PolicyRequest(TInt aAction, TInt aId) {
	typedef TInt (*TReply)(TPolicyClient*, TInt);
	TInt error = KErrInUse;
	if (aId == iPolicyId && aAction == 2 && iState == ERequesting) {
		if (iTone) {
			error = KErrNone;
		} else {
			error = iMixer.Open(iRate, iSession.iFormat.iChannels, iSession.iMp3);
			if (!error)
				error = iChunk.CreateGlobal(KNullDesC, iBytes, iBytes, EOwnerThread);
			if (!error)
				TRAP(error, SetGainL(iSession.iVolume, iSession.iLeft));
		}
		if (!error)
			iState = EReserved;
	}
	TInt result = reinterpret_cast<TReply>(iLibrary.Lookup(4))(&iPolicy, error ? 1 : 0);
	if (result < 0 || (error && aId == iPolicyId))
		Finish(error ? error : result);
}

void CPlaybackRequest::PolicyEvent(const TPolicyEvent& aEvent) {
	if (iState == EFinished || aEvent.iId != iPolicyId)
		return;
	if (aEvent.iType != 1 || iState == ERequesting) {
		Finish(KErrInUse);
		return;
	}
	if (iState == EReserved) {
		iState = EPlaying;
		if (iTone) {
			TRAPD(error, iTone->StartL(iStatus, iSession.iVolume));
			if (error)
				Finish(error);
			else
				SetActive();
		} else {
			iDrain.Start();
			iSession.PlaybackComplete(KErrNone);
		}
	}
}

void CPlaybackRequest::RequestBufferL(RMessage2& aMessage) {
	if (iTone || aMessage.IsNull() || iOutstanding || IsActive() || iState != EPlaying)
		return;
	TPckgBuf<TBufferEvent> event;
	event().iSize = iBytes;
	event().iLast = 0;
	event().iCapacity = iBytes;
	event().iNewChunk = !iShared;
	aMessage.WriteL(2, event);
	iOutstanding = ETrue;
	if (iShared) {
		aMessage.Complete(KErrNone);
	} else {
		aMessage.Complete(iChunk);
		iShared = ETrue;
	}
}

static TInt CaptureDelay(TInt aPreference) {
	for (TUint i = 0; i < sizeof(KCaptureDelays) / sizeof(KCaptureDelays[0]); ++i) {
		if (KCaptureDelays[i].iPreference == aPreference)
			return KCaptureDelays[i].iDelayUs;
	}
	return 0;
}

static void ReadPackageL(const RMessage2& aMessage, TDes8& aPackage) {
	if (aMessage.GetDesLengthL(1) != aPackage.MaxLength())
		User::Leave(KErrArgument);
	aMessage.ReadL(1, aPackage);
	if (aPackage.Length() != aPackage.MaxLength())
		User::Leave(KErrArgument);
}

void CPlaybackRequest::SubmitL(const RMessage2& aMessage) {
	if (!iOutstanding)
		User::Leave(KErrNotReady);
	TPckgBuf<TBufferEvent> packet;
	ReadPackageL(aMessage, packet);
	TInt bytes = packet().iCapacity;
	TBool last = packet().iLast;
	if (bytes < 0 || (!bytes && !last) || bytes > iBytes || (!iDecoder && bytes % (iSession.iFormat.iChannels * 2)))
		User::Leave(KErrArgument);
	iOutstanding = EFalse;
	if (iDecoder) {
		iDecoder->Append(iChunk.Base(), bytes, last);
		TRAPD(error, DecodeL());
		if (error)
			Finish(error);
		return;
	}
	iSamples.Set(iChunk.Base(), bytes);
	iMixer.Submit(iSamples, last, iStatus);
	SetActive();
}

TInt CPlaybackRequest::SamplesPlayed() {
	return iMixer.Handle() ? iMixer.SamplesPlayed() : iFinalPosition;
}

void CPlaybackRequest::SetPausedL(TBool aPaused) {
	if (iState != EPlaying)
		User::Leave(KErrNotReady);
	User::LeaveIfError(iMixer.Pause(aPaused));
	if (!aPaused) {
		// PlayInitL closes the client chunk handle at 0xf82182b6 before rearming event 19.
		iShared = EFalse;
		iOutstanding = EFalse;
	}
}

void CPlaybackRequest::SetGainL(TInt aVolume, TInt aLeft) {
	if (iTone)
		iTone->SetVolume(aVolume);
	if (!iMixer.Handle())
		return;
	User::LeaveIfError(iMixer.SetGain(aVolume, aLeft));
}

void CPlaybackRequest::DoCancel() {
	if (iTone)
		iTone->Cancel();
	else
		iMixer.Stop();
}

void CPlaybackRequest::Finish(TInt aError) {
	if (iState == EFinished)
		return;
	iState = EFinished;
	iSession.iPaused = EFalse;
	iRelease.CallBack();
	if (iMixer.Handle())
		iFinalPosition = iMixer.SamplesPlayed();
	iOutstanding = EFalse;
	Cancel();
	iDrain.Cancel();
	iMixer.Close();
	iChunk.Close();
	delete iTone;
	iTone = NULL;
	iSession.PlaybackComplete(aError);
}

void CPlaybackRequest::DecodeL() {
	TBool last;
	if (!iDecoder->NextL(iSamples, last)) {
		iSession.PlaybackComplete(KErrNone);
		return;
	}
	iMixer.Submit(iSamples, last, iStatus);
	SetActive();
}

TInt CPlaybackRequest::RunError(TInt aError) {
	Finish(aError);
	return KErrNone;
}

void CPlaybackRequest::RunL() {
	if (iStatus.Int() != KErrNone) {
		Finish(iStatus.Int());
	} else if (iTone) {
		if (iTone->ContinueL(iStatus))
			SetActive();
		else
			Finish(KErrUnderflow);
	} else if (iDecoder) {
		DecodeL();
	} else {
		iSession.PlaybackComplete(KErrNone);
	}
}

void CDevSoundSession::PlaybackComplete(TInt aError) {
	if (!aError && !iPaused) {
		RMessage2& buffer = iEvents[EBufferSlot];
		TRAPD(error, iPlayback->RequestBufferL(buffer));
		if (error)
			buffer.Complete(error);
	}
	if (aError) {
		iPlayError = aError;
		if (!iEvents[EFinishedSlot].IsNull()) {
			iEvents[EFinishedSlot].Complete(iToneMode && iPlayError == KErrUnderflow ? KErrNone : iPlayError);
			iPlayError = KErrNone;
		}
	}
}

void CDevSoundSession::ReleaseFinishedPlayback() {
	if (iPlayback && iPlayback->iState == CPlaybackRequest::EFinished && !iPlayError) {
		delete iPlayback;
		iPlayback = NULL;
	}
}

void CDevSoundSession::PlayL(const RMessage2& aMessage) {
	if (!iInitialized || iRecording || iToneMode != (aMessage.Function() != EPlayInit))
		User::Leave(KErrNotReady);
	if (iPaused) {
		iPlayback->SetPausedL(EFalse);
		iPaused = EFalse;
		PlaybackComplete(KErrNone);
		return;
	}
	ReleaseFinishedPlayback();
	if (iPlayback)
		User::Leave(KErrInUse);
	CPlaybackRequest* request = new (ELeave) CPlaybackRequest(*this);
	CleanupStack::PushL(request);
	if (iToneMode) {
		request->iTone = new (ELeave) CToneJob(iRepeats, iSilence);
		if (aMessage.Function() == EPlaySequence) {
			request->iTone->SetSequenceL(aMessage);
		} else if (aMessage.Function() == EPlayDigits) {
			request->iTone->SetDigitsL(aMessage, iLengths);
		} else {
			TPckgBuf<TDevSoundSettings> settings;
			ReadPackageL(aMessage, settings);
			TInt second = aMessage.Function() == EPlayDual ? settings().iSecond : 0;
			if (aMessage.Function() == EPlayDual && second <= 0)
				User::Leave(KErrArgument);
			request->iTone->SetToneL(settings().iFrequency, second, settings().iDuration);
		}
	}
	request->StartL(iFormat.iRate, iClient);
	iPlayback = request;
	CleanupStack::Pop(request);
}

void CDevSoundSession::CancelEvent(TInt aSlot) {
	if (!iEvents[aSlot].IsNull())
		iEvents[aSlot].Complete(KErrCancel);
}

void CDevSoundSession::Stop() {
	delete iCapture;
	iCapture = NULL;
	delete iPlayback;
	iPlayback = NULL;
	iPaused = EFalse;
	iPlayError = KErrNone;
	CancelEvent(EBufferSlot);
	CancelEvent(EFinishedSlot);
}

CDevSoundSession::~CDevSoundSession() {
	Stop();
	CloseEffects();
	CancelEvent(EInitSlot);
	CancelEvent(EMessageSlot);
	if (Server())
		static_cast<CMMFDevSoundServer*>(const_cast<CServer2*>(Server()))->Disconnect();
}

void CDevSoundSession::InitializeL(const RMessage2& aMessage) {
	TPckgBuf<TDevSoundSettings> settings;
	ReadPackageL(aMessage, settings);
	if (aMessage.Function() == EInitializeUid && settings().iDeviceUid != KControlHwDevice)
		User::Leave(KErrNotSupported);
	TUint32 codec = aMessage.Function() == EInitializeFourCC ? settings().iFourCC : KPcm16;
	TBool record = settings().iState == KRecording;
	TBool tone = settings().iState == KTonePlaying;
	if (!record && !tone && settings().iState != KPlayback)
		User::Leave(KErrNotSupported);
	if (codec != KPcm16 && (tone || (codec != KAmr && (record || codec != KMp3))))
		User::Leave(KErrNotSupported);
	ReleaseFinishedPlayback();
	if (iPlayback || iCapture)
		User::Leave(KErrInUse);
	if (codec != KMp3)
		CloseEffects();
	iRecording = record;
	iToneMode = tone;
	TDtmfLengths defaults = { 250000, 50000, 250000 };
	iLengths = defaults;
	iRepeats = 0;
	iSilence = 0;
	iAmrPlayback = !record && codec == KAmr;
	iAmrMode = record && codec == KAmr ? KRateCount - 1 : -1;
	iEncoders = 0;
	iMp3 = codec == KMp3;
	TFormat mono = { ERate8000, 2, 1, KMonoBytes };
	TFormat stereo = { ERate44100, 2, 2, KStereoBytes };
	iFormat = iMp3 ? stereo : mono;
	if (record)
		iFormat.iBufferSize = iAmrMode >= 0 ? KAmrBytes : KCaptureBytes;
	iLeft = 50;
	iInitialized = ETrue;
}

void CDevSoundSession::SubscribeL(const RMessage2& aMessage) {
	TInt index = aMessage.Function() - EInitializeEvent;
	TInt slot = index / 2;
	if (index & 1) {
		CancelEvent(slot);
		aMessage.Complete(KErrNone);
		return;
	}
	RMessage2& event = iEvents[slot];
	if (!event.IsNull())
		User::Leave(KErrInUse);
	if (aMessage.Function() == EBufferEvent && aMessage.GetDesMaxLengthL(2) < TInt(sizeof(TBufferEvent)))
		User::Leave(KErrArgument);
	event = aMessage;
	if (iCapture && (slot == EBufferSlot || slot == EFinishedSlot))
		iCapture->Deliver();
	if (slot == EBufferSlot && iPlayback)
		PlaybackComplete(KErrNone);
	if (slot == EFinishedSlot && iPlayError)
		PlaybackComplete(iPlayError);
}

void CDevSoundSession::CloseEffects() {
	for (TInt i = 0; i < EEffectCount; ++i) {
		delete iEffects[i];
		iEffects[i] = NULL;
	}
}

void CDevSoundSession::EffectL(const RMessage2& aMessage) {
	TPckgBuf<TUint32> uid;
	ReadPackageL(aMessage, uid);
	TEffectType type;
	switch (uid()) {
		case KEqualizer: type = EEqualizer; break;
		case KStereoWidening: type = EWidening; break;
		case 0x10203827: type = EBassBoost; break;
		case 0x10203837: type = EReverb; break;
		default: User::Leave(KErrNotSupported); return;
	}
	TBool widening = type == EWidening;
	CMediaEffect*& client = iEffects[type];
	if (iRecording || iToneMode)
		User::Leave(KErrNotSupported);
	if (iInitialized && iFormat.iRate != ERate44100 && iFormat.iRate != ERate48000)
		User::Leave(KErrNotSupported);

	// E50 DevSoundEffectCI 0xf821fd0e writes a count and six externalized 20-byte descriptors.
	const TInt header = (sizeof(TEffectSettings) * 2 + 1) * 2;
	const TInt stride = 1 + sizeof(TBandSettings);
	TBuf8<1 + 6 * stride> packet;
	TPckgBuf<TEffectSettings> settings;
	TPckgBuf<TBandSettings> band;
	if (aMessage.Function() == EGetEffect) {
		TPckgBuf<TMediaEffect> state;
		CMediaEffect* effect = client;
		if (!effect) {
			effect = new (ELeave) CMediaEffect(type);
			CleanupStack::PushL(effect);
		}
		effect->iMixer.OpenMediaEffectL(state, type);
		if (type == EReverb || type == EBassBoost) {
			TRoomSettings room = {};
			room.iHeader.iEnabled = state().iEnabled;
			room.iHeader.iUpdateRights = state().iWritable;
			room.iRoom = state().iRoom;
			if (type == EReverb) {
				packet.Append(0x85);
				packet.Append(3);
				packet.Append(TPckgC<TRoomSettings>(room));
			} else {
				packet.Append(50);
				packet.Append(TPckgC<TEffectHeader>(room.iHeader));
			}
		} else {
			settings.FillZ();
			FillSettings(settings(), state(), widening);
			if (!widening)
				packet.Append(5);
			packet.Append(header);
			packet.Append(settings);
			for (TInt i = 0; !widening && i < 5; ++i) {
				band.FillZ();
				FillBand(band(), i, state().iLevel[i]);
				packet.Append(header);
				packet.Append(band);
			}
		}
		aMessage.WriteL(3, packet);
		if (!client) {
			CleanupStack::Pop(effect);
			client = effect;
		}
		aMessage.Complete(KErrNone);
		return;
	}
	if (!client)
		User::Leave(KErrNotReady);
	switch (aMessage.Function()) {
		case EApplyEffect: {
			aMessage.ReadL(2, packet);
			if (type == EReverb || type == EBassBoost) {
				TPckgBuf<TRoomSettings> room;
				if (type == EReverb) {
					if (packet.Length() != 114 || packet[0] != 0x85 || packet[1] != 3)
						User::Leave(KErrArgument);
					room.Copy(packet.Mid(2));
				} else {
					if (packet.Length() != 13 || packet[0] != 50)
						User::Leave(KErrArgument);
					room.FillZ();
					room.Replace(0, 12, packet.Mid(1));
				}
				if (room().iHeader.iEnforced)
					User::Leave(KErrNotSupported);
				TMediaEffect state = {};
				state.iEnabled = room().iHeader.iEnabled;
				state.iRoom = room().iRoom;
				client->iMixer.SetMediaEffectL(state);
				break;
			}
			if (widening) {
				if (packet.Length() != stride || packet[0] != header)
					User::Leave(KErrArgument);
				settings.Copy(packet.Mid(1));
				if (settings().iParameters.iWidth.iLevel != 0 && settings().iParameters.iWidth.iLevel != 100)
					User::Leave(KErrNotSupported);
			} else {
				if (packet.Length() != packet.MaxLength() || packet[0] != 5 || packet[1] != header)
					User::Leave(KErrArgument);
				settings.Copy(packet.Mid(2, sizeof(TEffectSettings)));
			}
			if (settings().iEnforced)
				User::Leave(KErrNotSupported);
			if (settings().iEnabled != 0 && settings().iEnabled != 1)
				User::Leave(KErrArgument);
			TMediaEffect levels = {};
			levels.iEnabled = settings().iEnabled;
			if (widening) {
				levels.iWidth = settings().iParameters.iWidth.iLevel;
			} else {
				// RM-170 repository 10203833 presets use IDs 0..4, DevSoundEffectCI uses 1..5.
				TInt firstId = packet[2 + stride];
				if (firstId > 1)
					User::Leave(KErrArgument);
				for (TInt i = 0; i < 5; ++i) {
					TInt offset = 1 + (i + 1) * stride;
					if (packet[offset] != header)
						User::Leave(KErrArgument);
					band.Copy(packet.Mid(offset + 1, sizeof(TBandSettings)));
					if (band().iId != firstId + i || band().iLevel < -1200 || band().iLevel > 1200)
						User::Leave(KErrArgument);
					levels.iLevel[i] = band().iLevel;
				}
			}
			client->iMixer.SetMediaEffectL(levels);
			break;
		}
		case EObserveEffect:
			client->ObserveL(aMessage);
			return;
		case ECancelEffect:
			client->Cancel();
			break;
		case EReleaseEffect:
			delete client;
			client = NULL;
			break;
	}
	aMessage.Complete(KErrNone);
}

void CDevSoundSession::CustomCommandL(const TDestination& aTarget, const RMessage2& aMessage) {
	TInt command = aMessage.Function();
	if (aTarget.iUid == KBuilder) {
		TPckgBuf<TDestination> dest;
		dest.FillZ();
		if (command == 0 && aTarget.iHandle == -2) {
			dest().iUid = KBuilder;
			dest().iHandle = KBuilderHandle;
			aMessage.WriteL(3, dest);
			return;
		}
		if (aTarget.iHandle != KBuilderHandle)
			User::Leave(KErrBadHandle);
		if (command == 1) {
			TPckgBuf<TUint32> uid;
			ReadPackageL(aMessage, uid);
			if (uid() != KSpeechEncoder || !iRecording || iAmrMode < 0)
				User::Leave(KErrNotSupported);
			dest().iUid = KSpeechEncoder;
			dest().iHandle = KEncoderHandle;
			aMessage.WriteL(3, dest);
			++iEncoders;
			return;
		}
		if (command == 2) {
			ReadPackageL(aMessage, dest);
			if (dest().iUid != KSpeechEncoder || dest().iHandle != KEncoderHandle || !iEncoders)
				User::Leave(KErrBadHandle);
			--iEncoders;
			return;
		}
		User::Leave(KErrNotSupported);
	}

	if (aTarget.iUid != KSpeechEncoder || aTarget.iHandle != KEncoderHandle || !iEncoders)
		User::Leave(KErrNotSupported);
	enum TSpeechCommand { ECountRates, EGetRates, ESetRate, EGetRate };
	switch (command) {
		case ECountRates:
			aMessage.WriteL(3, TPckgC<TInt>(KRateCount));
			break;
		case EGetRates:
			aMessage.WriteL(3, TPtrC8(reinterpret_cast<const TUint8*>(KAmrRates), sizeof(KAmrRates)));
			break;
		case ESetRate: {
			if (iCapture)
				User::Leave(KErrInUse);
			TPckgBuf<TInt> rate;
			ReadPackageL(aMessage, rate);
			for (TInt i = 0; i < KRateCount; ++i) {
				if (rate() == KAmrRates[i]) {
					iAmrMode = i;
					return;
				}
			}
			User::Leave(KErrNotSupported);
			break;
		}
		case EGetRate:
			aMessage.WriteL(3, TPckgC<TInt>(KAmrRates[iAmrMode]));
			break;
		default:
			User::Leave(KErrNotSupported);
	}
}

void CDevSoundSession::ServiceL(const RMessage2& aMessage) {
	if (aMessage.GetDesLength(0) >= 0) {
		TPckgBuf<TDestination> dest;
		aMessage.ReadL(0, dest);
		if (dest.Length() != sizeof(TDestination))
			User::Leave(KErrArgument);
		if (dest().iUid != KDevSound) {
			CustomCommandL(dest(), aMessage);
			aMessage.Complete(KErrNone);
			return;
		}
	}
	TInt request = aMessage.Function();
	if (request >= EApplyEffect && request <= ECancelEffect) {
		EffectL(aMessage);
		return;
	}
	if (request >= EInitializeEvent && request <= ECancelMessage) {
		SubscribeL(aMessage);
		return;
	}
	switch (request) {
		case EInitialize:
		case EInitializeUid:
		case EInitializeFourCC:
			InitializeL(aMessage);
			break;
		case ESetConfig: {
			if (!iInitialized)
				User::Leave(KErrNotReady);
			ReleaseFinishedPlayback();
			if (iPlayback || iCapture)
				User::Leave(KErrInUse);
			TPckgBuf<TDevSoundSettings> settings;
			ReadPackageL(aMessage, settings);
			TFormat config = settings().iConfig;
			if (config.iEncoding != 2)
				User::Leave(KErrNotSupported);
			if (config.iRate != ERate8000 && (config.iRate != ERate32000 || iMp3) && config.iRate != ERate44100 && config.iRate != ERate48000)
				User::Leave(KErrNotSupported);
			if (iRecording || iAmrPlayback) {
				if (config.iChannels != 1 || config.iRate != ERate8000)
					User::Leave(KErrNotSupported);
				break;
			}
			if ((iEffects[EEqualizer] || iEffects[EWidening] || iEffects[EBassBoost] || iEffects[EReverb]) && config.iRate != ERate44100 && config.iRate != ERate48000)
				User::Leave(KErrNotSupported);
			if (config.iChannels == 1) {
				if (iMp3 || iLeft != 50)
					User::Leave(KErrNotSupported);
				config.iBufferSize = KMonoBytes;
			} else if (config.iChannels == 2 && config.iRate != ERate8000) {
				config.iBufferSize = KStereoBytes;
			} else {
				User::Leave(KErrNotSupported);
			}
			iFormat = config;
			break;
		}
		case ECapabilities:
		case EConfig:
		case EMaxVolume:
		case EPlayBalance:
		case EVolume: {
			TPckgBuf<TDevSoundSettings> settings;
			settings.FillZ();
			TFormat supported = { ERate44100 | ERate48000, 2, 2, KStereoBytes };
			if (!iMp3) {
				supported.iRate |= ERate8000 | ERate32000;
				supported.iChannels = 3;
			}
			settings().iCapabilities = iRecording || iAmrPlayback ? iFormat : supported;
			settings().iConfig = iFormat;
			settings().iMaxVolume = KMaxVolume;
			settings().iVolume = iVolume;
			settings().iLeft = iLeft;
			settings().iRight = 100 - iLeft;
			aMessage.WriteL(2, settings);
			break;
		}
		case ESetPlayBalance: {
			TPckgBuf<TDevSoundSettings> settings;
			ReadPackageL(aMessage, settings);
			TInt left = settings().iLeft;
			if (left < 0 || left > 100 || settings().iRight != 100 - left)
				User::Leave(KErrArgument);
			if (iFormat.iChannels == 1 && left != 50)
				User::Leave(KErrNotSupported);
			if (iPlayback)
				iPlayback->SetGainL(iVolume, left);
			iLeft = left;
			break;
		}
		case ESetVolume: {
			TPckgBuf<TDevSoundSettings> settings;
			ReadPackageL(aMessage, settings);
			TInt volume = Max(0, Min(KMaxVolume, settings().iVolume));
			if (iPlayback)
				iPlayback->SetGainL(volume, iLeft);
			iVolume = volume;
			break;
		}
		case EInputTypeCount:
		case EOutputTypeCount: {
			TPckgBuf<TPrioritySettings> settings;
			ReadPackageL(aMessage, settings);
			const TUint32* codes = request == EInputTypeCount ? KInputTypes : KOutputTypes;
			TInt bytes = request == EInputTypeCount ? sizeof(KInputTypes) : sizeof(KOutputTypes);
			TPckgC<TInt> count(bytes / sizeof(TUint32));
			aMessage.WriteL(2, count);
			iTypes.Set(reinterpret_cast<const TUint8*>(codes), bytes);
			break;
		}
		case EDataTypes:
			if (!iTypes.Length())
				User::Leave(KErrNotReady);
			aMessage.WriteL(2, iTypes);
			break;
		case ESetPriority: {
			TPckgBuf<TPrioritySettings> settings;
			ReadPackageL(aMessage, settings);
			iPriority = settings();
			break;
		}
		case ERecordInit: {
			if (!iRecording)
				User::Leave(KErrNotReady);
			if (!aMessage.HasCapability(ECapabilityUserEnvironment))
				User::Leave(KErrPermissionDenied);
			if (iCapture)
				User::Leave(KErrInUse);
			CCapture* capture = new (ELeave) CCapture(iEvents[EBufferSlot], iEvents[EFinishedSlot]);
			CleanupStack::PushL(capture);
			capture->StartL(iAmrMode, iAmrMode >= 0 ? CaptureDelay(iPriority.iPreference) : 0);
			iCapture = capture;
			CleanupStack::Pop(capture);
			break;
		}
		case ERecordData:
			if (!aMessage.HasCapability(ECapabilityUserEnvironment))
				User::Leave(KErrPermissionDenied);
			if (!iCapture)
				User::Leave(KErrNotReady);
			iCapture->NextL();
			break;
		case ESamplesRecorded: {
			TPckgC<TInt> samples(iCapture ? iCapture->iSamples : 0);
			aMessage.WriteL(2, samples);
			break;
		}
		case ESetRepeats: {
			TPckgBuf<TInt> repeats;
			TPckgBuf<TInt64> silence;
			ReadPackageL(aMessage, repeats);
			aMessage.ReadL(2, silence);
			if (silence.Length() != sizeof(TInt64) || silence() < 0 || repeats() < -1)
				User::Leave(KErrArgument);
			iRepeats = repeats();
			iSilence = silence();
			break;
		}
		case ESetLengths: {
			TPckgBuf<TDevSoundSettings> settings;
			ReadPackageL(aMessage, settings);
			iLengths = settings().iLengths;
			break;
		}
		case EPlayTone:
		case EPlayDual:
		case EPlayDigits:
		case EPlaySequence:
		case EPlayInit:
			PlayL(aMessage);
			break;
		case EPlayData:
			if (!iPlayback)
				User::Leave(KErrNotReady);
			iPlayback->SubmitL(aMessage);
			break;
		case ESamplesPlayed: {
			TInt position = iPlayback ? iPlayback->SamplesPlayed() : 0;
			User::LeaveIfError(position);
			TPckgC<TInt> samples(position);
			aMessage.WriteL(2, samples);
			break;
		}
		case EPausePlayback:
			if (iCapture) {
				iCapture->PauseL();
				break;
			}
			if (!iPlayback || iToneMode)
				User::Leave(KErrNotReady);
			iPlayback->SetPausedL(ETrue);
			iPaused = ETrue;
			break;
		case EStop:
			Stop();
			break;
		default:
			User::Leave(KErrNotSupported);
	}
	aMessage.Complete(KErrNone);
}
