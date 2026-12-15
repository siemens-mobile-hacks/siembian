#include <e32base.h>
#include <e32math.h>
#include "midi_file.h"

enum TMidiState {
	EClosed,
	EOpen,
	EPlaying,
	EClosedEngaged = 5,
	EEngaged
};

enum TMidiNotification {
	EOpened = 0x101f8f85,
	EStarted = 0x101f8f86,
	EFinished = 0x101f8f89,
	EClosedEvent = 0x101f8f8b,
	EVolumeChanged = 0x101f8f8e
};

enum TMidiCommand {
	EGetRate = 7,
	ESetRate,
	EGetMaxRate,
	EGetMinRate,
	EGetTempo,
	ESetTempo,
	EGetPitch,
	ESetPitch,
	ESendMessage = 20,
	ENumberOfBanks = 23,
	EGetBankId,
	ENumberOfInstruments = 30,
	EGetInstrumentId,
	ESetInstrument = 34,
	EChannelVolume = 45,
	EMaxChannelVolume,
	EGetVolume = 49,
	EMaxVolume,
	ESetVolume,
	ESetVolumeRamp,
	EGetBalance,
	ESetBalance,
	EGetRepeats = 55,
	ESetRepeats,
	EGetInstrument = 60,
	EClose = 61,
	EStop = 62,
	EReceive = 63,
	ERetrieve = 64,
	ECancel = 65
};

enum TAudioDeviceCommand {
	EAudioSetVolume,
	EAudioMaxVolume,
	EAudioGetVolume,
	EAudioSetVolumeRamp,
	EAudioSetBalance,
	EAudioGetBalance
};

struct TAudioConfig {
	TInt iVolume;
	TInt iMaxVolume;
	TInt iBalance;
	TInt iReserved[13];
	TTimeIntervalMicroSeconds iRamp;
	TUint8 iTail[568];
};

__ASSERT_COMPILE(_FOFF(TAudioConfig, iRamp) == 64);
__ASSERT_COMPILE(sizeof(TAudioConfig) == 640);

struct TAudioEvent {
	TInt iCategory;
	TInt iError;
	TInt iReserved;
};

const TInt KMaxVolume = 10;

struct TMidiConfig {
	TInt iTracks;
	TInt iState;
	TInt iTempo;
	TInt iPitch;
	TAny* iMip;
	TInt iNotes;
	TInt iMaxNotes;
	TInt iVolume;
	TInt iMaxVolume;
	TTimeIntervalMicroSeconds iRamp;
	TInt iBalance;
	TInt iRepeats;
	TTimeIntervalMicroSeconds iFade;
};

__ASSERT_COMPILE(sizeof(TMidiConfig) == 64);

struct TMidiConfig2 {
	TInt iTrack;
	TBool iMuted;
	TInt iNote;
	TTimeIntervalMicroSeconds iDuration;
	TTimeIntervalMicroSeconds iStart;
	TInt iNoteOnVelocity;
	TInt iNoteOffVelocity;
	TInt iBanks;
	TBool iCustom;
	TInt iBankIndex;
	TInt iBankId;
	TInt iMemoryBankId;
	const TDesC* iFileName;
	const TDesC8* iBankData;
	const TDesC8* iInstrumentData;
	TBool iBankLoaded;
	TInt iInstruments;
	TInt iInstrumentIndex;
	TInt iInstrumentId;
	TInt iMemoryInstrumentId;
	TInt64 iPositionBeats;
	TInt64 iDurationBeats;
	TTimeIntervalMicroSeconds iStop;
	TInt iChannel;
	TReal32 iChannelVolume;
	TReal32 iMaxChannelVolume;
};

__ASSERT_COMPILE(sizeof(TMidiConfig2) == 136);
__ASSERT_COMPILE(_FOFF(TMidiConfig2, iBanks) == 40);
__ASSERT_COMPILE(_FOFF(TMidiConfig2, iInstrumentId) == 84);
__ASSERT_COMPILE(_FOFF(TMidiConfig2, iChannel) == 120);

struct TMidiConfig3 {
	TTimeIntervalMicroSeconds iCallbackInterval;
	TInt64 iCallbackBeats;
	TInt iBytesProcessed;
	TTimeIntervalMicroSeconds iTimeStamp;
	TInt iRepeats;
	TTimeIntervalMicroSeconds iTrailingSilence;
	TInt iRate;
	TInt iMaxRate;
	TInt iMinRate;
	const TDesC8* iMessage;
};

__ASSERT_COMPILE(sizeof(TMidiConfig3) == 64);
__ASSERT_COMPILE(_FOFF(TMidiConfig3, iMessage) == 60);
__ASSERT_COMPILE(_FOFF(TMidiConfig3, iBytesProcessed) == 16);

struct TControllerMessage {
	RMessagePtr2 iMessage;
	TInt iFunction;
	TInt iPadding[6];
	TUid iInterface;
	TInt iHandle;
	TInt iReserved[3];
	TBool iCompleted;

	void Complete(TInt aResult) {
		iMessage.Complete(aResult);
		iCompleted = ETrue;
	}
};

__ASSERT_COMPILE(sizeof(TControllerMessage) == 56);

struct TMidiNotificationData {
	TInt iType;
	TInt iError;
	TInt iOldState;
	TInt iNewState;
	TInt64 iMicroseconds;
	TInt64 iMicrobeats;
	TInt iChannel;
	TReal32 iLevel;
	TInt iMute;
	TInt iMetaData;
	TInt iMipCount;
	TInt iPolyphony;
	TInt iBank;
	TInt iInstrument;
	TInt iTempo;
};

const TInt KEventBytes = _FOFF(TMidiNotificationData, iTempo) + sizeof(TInt);
__ASSERT_COMPILE(KEventBytes == 68);

class MSource {
public:
	virtual ~MSource() {}
	virtual TUid DataSourceType() const = 0;
	virtual TUint SourceDataTypeCode(TInt64) = 0;
	virtual TInt SetSourceDataTypeCode(TUint, TInt64) = 0;
	virtual void FillBufferL(CBase*, TAny*, TInt64) = 0;
	virtual void BufferEmptiedL(CBase*) = 0;
	virtual TBool CanCreateSourceBuffer() = 0;
	virtual CBase* CreateSourceBufferL(TInt64, TBool&) = 0;
	virtual CBase* CreateSourceBufferL(TInt64, CBase&, TBool&) = 0;
	virtual TInt SourceThreadLogon(TAny*) = 0;
	virtual void SourceThreadLogoff() = 0;
	virtual void NegotiateSourceL(TAny*) = 0;
	virtual TBool SourceSampleConvert() = 0;
	virtual void SourcePrimeL() = 0;
	virtual void SourcePlayL() = 0;
	virtual void SourcePauseL() = 0;
	virtual void SourceStopL() = 0;
};

class CDataBuffer : public CBase {
public:
	virtual void SetStatus(TInt) = 0;
	virtual TUint BufferSize() const = 0;
	virtual void SetPosition(TUint) = 0;
	virtual TUint Position() const = 0;
	virtual TInt RequestSize() const = 0;
	virtual TDes8& Data() = 0;
};

class CClip : public CBase, public MSource {
public:
	virtual void ReadBufferL(TInt, CDataBuffer*, TInt, TAny*) = 0;
	virtual void WriteBufferL(TInt, CDataBuffer*, TInt, TAny*) = 0;
	virtual void ReadBufferL(CDataBuffer*, TInt, TAny*) = 0;
	virtual void WriteBufferL(CDataBuffer*, TInt, TAny*) = 0;
	virtual void ReadBufferL(CDataBuffer*, TInt) = 0;
	virtual void WriteBufferL(CDataBuffer*, TInt) = 0;
	virtual TInt64 BytesFree() = 0;
	virtual TInt Size() = 0;
};

class CMidiController;

class CMidiPlayback : public CActive {
public:
	CMidiPlayback(CMidiController& aController);
	~CMidiPlayback();
	void StartL(const RArray<TMidiEvent>& aEvents, TInt64 aPosition, TInt64 aRampUs);
	TInt SetVolume(TInt aVolume);
	TInt SetBalance(TInt aBalance);
	TInt SetRate(TInt aRate);
	TInt Send(const TMidiEvent& aEvent);
	TInt ChannelCommand(TInt aCommand, TMidiConfig2& aConfig, const RArray<TMidiEvent>& aEvents, TUint32 aSlot);
	void ResetChanges();
	TInt SetTempo(TInt aMicroBpm);
	TInt Tempo(const RArray<TMidiEvent>& aEvents, TInt64 aPosition);
	TInt SetPitch(TInt aCents);
	TInt SetRepeats(TInt aCount, TInt64 aSilenceUs);
	TInt64 Position();
	TInt FadeOut(TInt64 aDurationUs);
	TInt iRepeats;
	TInt iRate;
	TInt iPitchCents;
	TInt iBpm;
	TBool iFixedTime;
	TInt iBalance;
private:
	void DoCancel();
	void RunL();
	CMidiController& iController;
	RSiemensMidi iChannel;
	TPtrC8 iData;
	RArray<TMidiEvent> iTail;
	RArray<TMidiEvent> iChanges;
	TInt iApplied;
	TInt iPass;
	TPtrC8 iSong;
	TMidiStart iStart;
	TInt64 iSilenceUs;
};

typedef void (*TDispatch)(CMidiController*, TControllerMessage&);
typedef TInt (*TSendEvent)(CMidiController*, const TAudioEvent&);
typedef void (*TDestroy)(CMidiController*);
typedef CDataBuffer* (*TNewBuffer)(TInt);

class CMidiController : public CBase {
public:
	static CBase* NewL();
	static CBase* NewAudioL();
	~CMidiController();
	virtual void HandleRequestL(TControllerMessage& aMessage);
	virtual void AddDataSourceL(MSource& aSource);
	virtual void AddDataSinkL(TAny*) {}
	virtual void RemoveDataSourceL(MSource& aSource);
	virtual void RemoveDataSinkL(TAny*) {}
	virtual void ResetL();
	virtual void PrimeL();
	virtual void PrimeL(TControllerMessage& aMessage);
	virtual void PlayL();
	virtual void PlayL(TControllerMessage& aMessage);
	virtual void PauseL();
	virtual void PauseL(TControllerMessage& aMessage);
	virtual void StopL();
	virtual void StopL(TControllerMessage& aMessage);
	virtual TTimeIntervalMicroSeconds PositionL() const;
	virtual void SetPositionL(const TTimeIntervalMicroSeconds& aPosition);
	virtual TTimeIntervalMicroSeconds DurationL() const;
	virtual void SetPrioritySettings(const TAny*) {}
	virtual void CustomCommand(TControllerMessage& aMessage);
	virtual void GetNumberOfMetaDataEntriesL(TInt& aCount) { aCount = 0; }
	virtual CBase* GetMetaDataEntryL(TInt) { User::Leave(KErrNotFound); return NULL; }
	void Finished(TInt aError);
private:
	void Notify(TMidiNotification aType, TMidiState aState, TInt aError);
	void Deliver();
	TInt SendMessage(TControllerMessage& aMessage);
	TInt BankCommand(TControllerMessage& aMessage);
	TInt AudioCommand(TControllerMessage& aMessage);
	TInt SetVolume(TInt aVolume);
	TAny* iMetaData;
	TUid iDestructorKey;
	TAny* iEventHandler;
	TAny* iObjects;
	TAny* iParsers;
	RLibrary iFramework;
	RLibrary iBuffers;
	TDispatch iDispatch;
	TDestroy iDestroy;
	TSendEvent iSendEvent;
	TNewBuffer iNewBuffer;
	CMidiPlayback* iPlayback;
	MSource* iSource;
	RArray<TMidiEvent> iEvents;
	TMidiState iState;
	TInt64 iDuration;
	TInt64 iPosition;
	TInt64 iRampUs;
	TBool iFading;
	TInt iVolume;
	RMessagePtr2 iReceiver;
	RArray<TMidiNotificationData> iQueue;
};

CMidiPlayback::CMidiPlayback(CMidiController& aController)
	: CActive(EPriorityStandard), iRate(KMidiNormalRate), iController(aController) {
	CActiveScheduler::Add(this);
}

CMidiPlayback::~CMidiPlayback() {
	Cancel();
	iChannel.Close();
	iTail.Close();
	iChanges.Close();
}

TInt CMidiPlayback::SetVolume(TInt aVolume) {
	if (!iChannel.Handle()) {
		TInt r = iChannel.Open();
		if (r != KErrNone)
			return r;
	}
	return iChannel.SetVolume((aVolume * 15 + KMaxVolume / 2) / KMaxVolume);
}

TInt CMidiPlayback::SetBalance(TInt aBalance) {
	if (aBalance < -100 || aBalance > 100)
		return KErrArgument;
	if (IsActive()) {
		TInt r = iChannel.SetBalance(aBalance);
		if (r != KErrNone)
			return r;
	}
	iBalance = aBalance;
	return KErrNone;
}

TInt CMidiPlayback::SetPitch(TInt aCents) {
	if (aCents < -KMidiMaxPitchCents || aCents > KMidiMaxPitchCents)
		return KErrNotSupported;
	if (IsActive()) {
		TInt r = iChannel.SetPitch(aCents);
		if (r != KErrNone)
			return r;
	}
	iPitchCents = aCents;
	return KErrNone;
}

TInt CMidiPlayback::SetTempo(TInt aMicroBpm) {
	if (aMicroBpm < 1000000)
		return KErrArgument;
	if (iFixedTime)
		return KErrNotSupported;
	TInt bpm = Min(2048, Max(4, aMicroBpm / 1000000));
	if (IsActive()) {
		TInt r = iChannel.SetTempo(bpm);
		if (r != KErrNone)
			return r;
	}
	iBpm = bpm;
	return KErrNone;
}

static TInt QuarterUsAt(const RArray<TMidiEvent>& aEvents, TUint32 aSlot) {
	TInt us = KMidiDefaultUs;
	for (TInt i = 0; i < aEvents.Count() && aEvents[i].iSlot <= aSlot; ++i) {
		const TMidiEvent& event = aEvents[i];
		if (event.IsPattern())
			us = KMidiDefaultUs;
		else if (event.iStatus == KMidiTempoEvent)
			us = event.QuarterUs();
	}
	return us;
}

TInt CMidiPlayback::Tempo(const RArray<TMidiEvent>& aEvents, TInt64 aPosition) {
	if (IsActive())
		return iChannel.Tempo(EFalse);
	return iBpm ? iBpm : MidiBpm(QuarterUsAt(aEvents, aPosition / 5000));
}

void CMidiPlayback::ResetChanges() {
	iChanges.Reset();
	iApplied = 0;
	iPass = 1;
}

TInt CMidiPlayback::Send(const TMidiEvent& aEvent) {
	TInt r = iChanges.Append(aEvent);
	if (r != KErrNone || !IsActive())
		return r;
	TInt pass = iChannel.SendMessage(aEvent);
	if (pass < 0) {
		iChanges.Remove(iChanges.Count() - 1);
		return pass;
	}
	if (pass != iPass) {
		while (iChanges.Count() > 1)
			iChanges.Remove(iChanges.Count() - 2);
		iPass = pass;
	}
	iApplied = iChanges.Count();
	return KErrNone;
}

static TInt ChannelDecibels(TInt aLevel, TReal32& aDecibels) {
	if (!aLevel) {
		aDecibels = -KMaxTReal32;
		return KErrNone;
	}
	TReal gain;
	TInt r = Math::Log(gain, aLevel / 127.0);
	if (r == KErrNone)
		aDecibels = TReal32(40 * gain);
	return r;
}

TInt CMidiPlayback::ChannelCommand(TInt aCommand, TMidiConfig2& aConfig, const RArray<TMidiEvent>& aEvents, TUint32 aSlot) {
	TInt channel = aConfig.iChannel;
	if (TUint(channel) >= 16)
		return KErrArgument;
	TInt standard = (channel == 9 ? 120 : 121) << 7;
	TBool volume = aCommand == EChannelVolume;
	TUint8 status = (volume ? 0xb0 : 0xc0) | channel;
	if (aCommand == ESetInstrument) {
		if (TUint(aConfig.iInstrumentId) >= 128)
			return KErrArgument;
		if (aConfig.iBankId != 0 && aConfig.iBankId != standard)
			return KErrNotFound;
		TMidiEvent change = { aSlot, status, TUint8(aConfig.iInstrumentId), TUint8(aConfig.iBankId == 0), 0 };
		return Send(change);
	}
	if (IsActive() && iChannel.Pass() != iPass)
		ResetChanges();
	const TMidiEvent* last = NULL;
	for (TInt i = 0; i < aEvents.Count() && aEvents[i].iSlot <= aSlot; ++i) {
		const TMidiEvent& event = aEvents[i];
		if (event.IsPattern() || (event.iStatus == status && (!volume || event.iFirst == 7)))
			last = &event;
	}
	for (TInt i = iApplied - 1; i >= 0; --i) {
		const TMidiEvent& change = iChanges[i];
		if (last && change.iSlot <= last->iSlot)
			break;
		if (change.iSlot <= aSlot && change.iStatus == status && (!volume || change.iFirst == 7)) {
			last = &change;
			break;
		}
	}
	if (last && last->IsPattern())
		last = NULL;
	if (volume)
		return ChannelDecibels(last ? last->iSecond : 100, aConfig.iChannelVolume);
	aConfig.iInstrumentId = last ? last->iFirst : 0;
	aConfig.iBankId = last && last->iSecond ? 0 : standard;
	return KErrNone;
}

TInt CMidiPlayback::SetRate(TInt aRate) {
	if (aRate < KMidiMinRate || aRate > KMidiMaxRate)
		return KErrArgument;
	if (IsActive()) {
		TInt r = iChannel.SetRate(aRate);
		if (r != KErrNone)
			return r;
	}
	iRate = aRate;
	return KErrNone;
}

TInt CMidiPlayback::SetRepeats(TInt aCount, TInt64 aSilenceUs) {
	if (aCount < 0 || aSilenceUs < 0)
		return KErrArgument;
	if (IsActive()) {
		TInt r = iChannel.SetRepeats(aCount, aSilenceUs);
		if (r != KErrNone)
			return r;
	}
	iRepeats = aCount;
	iSilenceUs = aSilenceUs;
	return KErrNone;
}

TInt CMidiPlayback::FadeOut(TInt64 aDurationUs) {
	TInt r = iChannel.FadeOut(aDurationUs);
	if (r == KErrNone)
		r = SetRepeats(0, 0);
	return r;
}

TInt64 CMidiPlayback::Position() {
	return TInt64(Max(0, iChannel.PositionSlots())) * 5000;
}

class TMidiCursor {
public:
	void Advance(const TMidiEvent& aEvent);
	void RestoreL(RArray<TMidiEvent>& aTail) const;
private:
	struct TChannel {
		TMidiEvent iProgram;
		TMidiEvent iVolume;
		TMidiEvent iPan;
		TMidiEvent iSustain;
		TMidiEvent iPitch;
	};
	struct TNote {
		TMidiEvent iEvent;
		TUint8 iProgram;
		TBool iHeld;
	};
	TChannel iChannels[16];
	TNote iNotes[64];
	TInt iCount;
};

void TMidiCursor::Advance(const TMidiEvent& aEvent) {
	TInt index = aEvent.iStatus & 15;
	TChannel& channel = iChannels[index];
	TInt type = aEvent.iStatus & 0xf0;
	TMidiEvent event = aEvent;
	event.iSlot = 0;
	if (type == 0xc0) {
		channel.iProgram = event;
	} else if (type == 0xe0) {
		channel.iPitch = event;
	} else if (type == 0xb0) {
		switch (event.iFirst) {
			case 7:
				channel.iVolume = event;
				return;
			case 10:
				channel.iPan = event;
				return;
			case 64:
				channel.iSustain = event;
				if (event.iSecond >= 64)
					return;
				break;
			case 120:
			case 123:
				break;
			default:
				return;
		}
		TInt keep = 0;
		for (TInt i = 0; i < iCount; ++i) {
			const TNote& note = iNotes[i];
			if ((note.iEvent.iStatus & 15) != index || (event.iFirst == 64 && !note.iHeld))
				iNotes[keep++] = note;
		}
		iCount = keep;
	} else if (type == 0x90 && event.iSecond) {
		if (index == 9)
			return;
		if (iCount == 64)
			Mem::Move(iNotes, iNotes + 1, --iCount * sizeof(TNote));
		TNote& note = iNotes[iCount++];
		note.iEvent = event;
		note.iProgram = channel.iProgram.iFirst;
		note.iHeld = EFalse;
	} else if (type == 0x80 || type == 0x90) {
		for (TInt i = 0; i < iCount; ++i) {
			TNote& note = iNotes[i];
			if (note.iHeld || (note.iEvent.iStatus & 15) != index || note.iEvent.iFirst != event.iFirst)
				continue;
			if (channel.iSustain.iSecond >= 64) {
				note.iHeld = ETrue;
			} else {
				--iCount;
				Mem::Move(iNotes + i, iNotes + i + 1, (iCount - i) * sizeof(TNote));
			}
			break;
		}
	}
}

void TMidiCursor::RestoreL(RArray<TMidiEvent>& aTail) const {
	for (TInt i = 0; i < 16; ++i) {
		const TChannel& channel = iChannels[i];
		if (channel.iVolume.iStatus)
			aTail.AppendL(channel.iVolume);
		if (channel.iPan.iStatus)
			aTail.AppendL(channel.iPan);
		if (channel.iPitch.iStatus)
			aTail.AppendL(channel.iPitch);
		if (channel.iSustain.iStatus)
			aTail.AppendL(channel.iSustain);
	}
	TUint8 programs[16] = {};
	for (TInt i = 0; i < iCount; ++i) {
		const TNote& note = iNotes[i];
		TInt channel = note.iEvent.iStatus & 15;
		if (programs[channel] != note.iProgram) {
			TMidiEvent program = { 0, TUint8(0xc0 | channel), note.iProgram, 0, 0 };
			aTail.AppendL(program);
			programs[channel] = note.iProgram;
		}
		aTail.AppendL(note.iEvent);
		if (note.iHeld) {
			TMidiEvent off = note.iEvent;
			off.iSecond = 0;
			aTail.AppendL(off);
		}
	}
	for (TInt i = 0; i < 16; ++i) {
		if (programs[i] != iChannels[i].iProgram.iFirst)
			aTail.AppendL(iChannels[i].iProgram);
	}
}

void CMidiPlayback::StartL(const RArray<TMidiEvent>& aEvents, TInt64 aPosition, TInt64 aRampUs) {
	const RArray<TMidiEvent>* events = &aEvents;
	if (aPosition || iChanges.Count()) {
		TUint32 slot = aPosition / 5000;
		iTail.Reset();
		TMidiCursor cursor = TMidiCursor();
		TInt i = 0;
		TInt change = 0;
		while (i < aEvents.Count() && aEvents[i].iSlot < slot) {
			while (change < iChanges.Count() && iChanges[change].iSlot <= aEvents[i].iSlot)
				cursor.Advance(iChanges[change++]);
			if (aEvents[i].IsPattern()) {
				Mem::FillZ(&cursor, sizeof(cursor));
			} else {
				cursor.Advance(aEvents[i]);
			}
			++i;
		}
		while (change < iChanges.Count() && iChanges[change].iSlot < slot)
			cursor.Advance(iChanges[change++]);
		if (i < aEvents.Count() && (aEvents[i].iSlot > slot || aEvents[i].iStatus < 0xf0))
			cursor.RestoreL(iTail);
		while (change < iChanges.Count()) {
			TMidiEvent event = iChanges[change++];
			event.iSlot = 0;
			iTail.AppendL(event);
		}
		for (; i < aEvents.Count(); ++i) {
			TMidiEvent event = aEvents[i];
			event.iSlot -= slot;
			iTail.AppendL(event);
		}
		events = &iTail;
	}
	iData.Set(reinterpret_cast<const TUint8*>(&(*events)[0]), events->Count() * sizeof(TMidiEvent));
	iSong.Set(reinterpret_cast<const TUint8*>(&aEvents[0]), aEvents.Count() * sizeof(TMidiEvent));
	iStart.iSong = &iSong;
	iStart.iPosition = aPosition / 5000;
	User::LeaveIfError(iChannel.SetPitch(iPitchCents));
	User::LeaveIfError(iChannel.SetTempo(iBpm, QuarterUsAt(aEvents, iStart.iPosition)));
	User::LeaveIfError(iChannel.SetRate(iRate));
	User::LeaveIfError(iChannel.SetBalance(iBalance));
	User::LeaveIfError(iChannel.SetRamp(aRampUs));
	User::LeaveIfError(iChannel.SetRepeats(iRepeats, iSilenceUs));
	iPass = 1;
	iApplied = iChanges.Count();
	iChannel.Play(iStatus, iData, &iStart);
	SetActive();
}

void CMidiPlayback::DoCancel() {
	if (iChannel.Pass() != iPass)
		ResetChanges();
	iBpm = iChannel.Tempo(ETrue);
	iChannel.Stop();
}

void CMidiPlayback::RunL() {
	iBpm = iChannel.Tempo(ETrue);
	iController.Finished(iStatus.Int());
}

void CMidiController::Finished(TInt aError) {
	if (!iFading || aError != KErrNone) {
		iPosition = 0;
		iPlayback->iBpm = 0;
		iPlayback->ResetChanges();
	}
	iFading = EFalse;
	if (iSendEvent) {
		iState = EOpen;
		TAudioEvent event = { 0x101f7ea0, aError, 0 };
		iSendEvent(this, event);
	} else {
		Notify(EFinished, EEngaged, aError);
	}
}

CBase* CMidiController::NewL() {
	CMidiController* self = new(ELeave) CMidiController;
	CleanupStack::PushL(self);
	User::LeaveIfError(self->iFramework.Load(_L("MMFControllerFramework.dll")));
	self->iDispatch = reinterpret_cast<TDispatch>(self->iFramework.Lookup(25));
	self->iDestroy = reinterpret_cast<TDestroy>(self->iFramework.Lookup(35));
	User::LeaveIfError(self->iBuffers.Load(_L("MMFServerBaseClasses.dll")));
	self->iNewBuffer = reinterpret_cast<TNewBuffer>(self->iBuffers.Lookup(52));
	if (!self->iDispatch || !self->iDestroy || !self->iNewBuffer)
		User::Leave(KErrNotSupported);
	self->iVolume = 9;
	self->iPlayback = new(ELeave) CMidiPlayback(*self);
	CleanupStack::Pop(self);
	return self;
}

CBase* CMidiController::NewAudioL() {
	CMidiController* self = static_cast<CMidiController*>(NewL());
	self->iSendEvent = reinterpret_cast<TSendEvent>(self->iFramework.Lookup(26));
	if (!self->iSendEvent) {
		delete self;
		User::Leave(KErrNotSupported);
	}
	return self;
}

CMidiController::~CMidiController() {
	delete iPlayback;
	iEvents.Close();
	if (!iReceiver.IsNull())
		iReceiver.Complete(KErrCancel);
	iQueue.Close();
	if (iDestroy)
		iDestroy(this);
	iBuffers.Close();
	iFramework.Close();
}

void CMidiController::HandleRequestL(TControllerMessage& aMessage) {
	iDispatch(this, aMessage);
}

void CMidiController::AddDataSourceL(MSource& aSource) {
	if (iSource)
		User::Leave(KErrInUse);
	TInt type = aSource.DataSourceType().iUid;
	if (type != 0x101f53b1 && type != 0x101f53b2)
		User::Leave(KErrNotSupported);
	CClip& clip = static_cast<CClip&>(aSource);
	aSource.SourcePrimeL();
	TInt size = clip.Size();
	if (size <= 0)
		User::Leave(KErrCorrupt);
	CDataBuffer* data = iNewBuffer(size);
	CleanupStack::PushL(data);
	clip.ReadBufferL(data, 0);
	if (data->Data().Length() != size)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(ParseMidiFile(data->Data(), iEvents, &iPlayback->iFixedTime));
	CleanupStack::PopAndDestroy(data);
	iSource = &aSource;
	iDuration = TInt64(iEvents[iEvents.Count() - 1].iSlot) * 5000;
	if (iState == EClosedEngaged) {
		TRAPD(r, PlayL());
		if (r != KErrNone) {
			iSource = NULL;
			iDuration = 0;
			iEvents.Reset();
			User::Leave(r);
		}
	} else {
		Notify(EOpened, EOpen, KErrNone);
	}
}

void CMidiController::RemoveDataSourceL(MSource& aSource) {
	if (&aSource != iSource)
		return;
	TBool engaged = iState == EClosedEngaged;
	ResetL();
	if (engaged)
		iState = EClosedEngaged;
}

void CMidiController::ResetL() {
	iPlayback->Cancel();
	iEvents.Reset();
	iSource = NULL;
	iFading = EFalse;
	iPlayback->iFixedTime = EFalse;
	iPlayback->iBpm = 0;
	iPlayback->ResetChanges();
	iPosition = 0;
	iDuration = 0;
	iPlayback->SetRepeats(0, 0);
	iState = EClosed;
}

void CMidiController::PrimeL() {
	if (!iSource)
		User::Leave(KErrNotReady);
}

void CMidiController::PrimeL(TControllerMessage& aMessage) {
	PrimeL();
	aMessage.Complete(KErrNone);
}

void CMidiController::PlayL() {
	PrimeL();
	if (iPlayback->IsActive())
		User::Leave(KErrInUse);
	User::LeaveIfError(iPlayback->SetVolume(iVolume));
	iPlayback->StartL(iEvents, iPosition, iRampUs);
	iFading = EFalse;
	Notify(EStarted, EPlaying, KErrNone);
}

void CMidiController::PlayL(TControllerMessage& aMessage) {
	PlayL();
	aMessage.Complete(KErrNone);
}

void CMidiController::PauseL() {
	if (iState != EPlaying)
		User::Leave(KErrNotReady);
	iPosition = PositionL().Int64();
	iPlayback->Cancel();
	Notify(EFinished, EEngaged, KErrNone);
}

void CMidiController::PauseL(TControllerMessage& aMessage) {
	PauseL();
	aMessage.Complete(KErrNone);
}

void CMidiController::StopL() {
	if (iState == EPlaying)
		PauseL();
	if (iSendEvent)
		iPosition = 0;
	iPlayback->SetRepeats(0, 0);
}

void CMidiController::StopL(TControllerMessage& aMessage) {
	StopL();
	aMessage.Complete(KErrNone);
}

TTimeIntervalMicroSeconds CMidiController::PositionL() const {
	TInt64 position = iPosition;
	if (iPlayback->IsActive() && !iFading)
		position = iPlayback->Position();
	return TTimeIntervalMicroSeconds(Min(position, iDuration));
}

void CMidiController::SetPositionL(const TTimeIntervalMicroSeconds& aPosition) {
	PrimeL();
	TInt64 position = Max(TInt64(0), Min(aPosition.Int64(), iDuration));
	TBool playing = iPlayback->IsActive();
	iPlayback->Cancel();
	iPlayback->iBpm = 0;
	iPlayback->ResetChanges();
	if (playing) {
		iFading = EFalse;
		TRAPD(r, iPlayback->StartL(iEvents, position, 0));
		if (r != KErrNone) {
			Finished(r);
			User::Leave(r);
		}
	}
	iPosition = position;
}

TTimeIntervalMicroSeconds CMidiController::DurationL() const {
	return TTimeIntervalMicroSeconds(iDuration);
}

void CMidiController::Deliver() {
	if (!iReceiver.IsNull() && iQueue.Count()) {
		TPckgBuf<TInt> length(KEventBytes);
		TInt r = iReceiver.Write(3, length);
		iReceiver.Complete(r);
	}
}

void CMidiController::Notify(TMidiNotification aType, TMidiState aState, TInt aError) {
	if (iSendEvent) {
		iState = aState;
		return;
	}
	TMidiNotificationData event = {};
	event.iType = aType;
	event.iError = aError;
	event.iOldState = iState;
	event.iNewState = aState;
	event.iMicroseconds = aType == EClosedEvent ? 0 : iDuration;
	TInt r = iQueue.Append(event);
	if (r != KErrNone) {
		if (!iReceiver.IsNull())
			iReceiver.Complete(r);
		return;
	}
	if (aType == EClosedEvent)
		iPosition = 0;
	iState = aState;
	Deliver();
}

TInt CMidiController::SetVolume(TInt aVolume) {
	if (aVolume < 0 || aVolume > KMaxVolume)
		return KErrArgument;
	if (iPlayback->IsActive()) {
		TInt r = iPlayback->SetVolume(aVolume);
		if (r != KErrNone)
			return r;
	}
	iVolume = aVolume;
	return KErrNone;
}

TInt CMidiController::AudioCommand(TControllerMessage& aMessage) {
	if (aMessage.iInterface.iUid != 0x101f76d6)
		return KErrNotSupported;
	TPckgBuf<TAudioConfig> config;
	switch (aMessage.iFunction) {
		case EAudioGetBalance:
		case EAudioGetVolume:
		case EAudioMaxVolume:
			config.FillZ(sizeof(TAudioConfig));
			config().iBalance = iPlayback->iBalance;
			config().iVolume = iVolume;
			config().iMaxVolume = KMaxVolume;
			return aMessage.iMessage.Write(3, config);
		case EAudioSetBalance:
		case EAudioSetVolume:
		case EAudioSetVolumeRamp: {
			TInt r = aMessage.iMessage.Read(1, config);
			if (r != KErrNone)
				return r;
			if (config.Length() != sizeof(TAudioConfig))
				return KErrArgument;
			if (aMessage.iFunction == EAudioSetBalance)
				return iPlayback->SetBalance(config().iBalance);
			if (aMessage.iFunction == EAudioSetVolume)
				return SetVolume(config().iVolume);
			if (config().iRamp.Int64() < 0)
				return KErrArgument;
			iRampUs = config().iRamp.Int64();
			return KErrNone;
		}
		default:
			return KErrNotSupported;
	}
}

TInt CMidiController::SendMessage(TControllerMessage& aMessage) {
	TPckgBuf<TMidiConfig3> config;
	TInt r = aMessage.iMessage.Read(1, config);
	if (r != KErrNone)
		return r;
	if (config.Length() != sizeof(TMidiConfig3) || !config().iMessage)
		return KErrArgument;
	const TDesC8& data = *config().iMessage;
	if (!data.Length())
		return KErrCorrupt;
	TUint8 status = data[0];
	if (status < 0x80 || status >= 0xf0)
		return KErrNotSupported;
	TInt bytes = (status & 0xe0) == 0xc0 ? 2 : 3;
	if (data.Length() < bytes)
		return KErrCorrupt;
	TMidiEvent event = { TUint32(PositionL().Int64() / 5000), status, data[1], 0, 0 };
	if (bytes == 3)
		event.iSecond = data[2];
	if (event.iFirst >= 128 || event.iSecond >= 128)
		return KErrCorrupt;
	switch (status & 0xf0) {
		case 0xb0:
			if (event.iFirst != 7 && event.iFirst != 10 && event.iFirst != 64 && event.iFirst != 120 && event.iFirst != 123)
				return KErrNotSupported;
			break;
		case 0xa0:
		case 0xd0:
			return KErrNotSupported;
	}
	TBool volume = (status & 0xf0) == 0xb0 && event.iFirst == 7;
	TMidiNotificationData change = {};
	if (volume) {
		change.iType = EVolumeChanged;
		change.iChannel = status & 15;
		r = ChannelDecibels(event.iSecond, change.iLevel);
		if (r != KErrNone)
			return r;
		r = iQueue.Reserve(iQueue.Count() + 1);
		if (r != KErrNone)
			return r;
	}
	r = iPlayback->Send(event);
	if (r != KErrNone)
		return r;
	if (volume) {
		iQueue.Append(change);
		Deliver();
	}
	config().iBytesProcessed = bytes;
	return aMessage.iMessage.Write(3, config);
}

TInt CMidiController::BankCommand(TControllerMessage& aMessage) {
	TPckgBuf<TMidiConfig2> config;
	TInt r = aMessage.iMessage.Read(1, config);
	if (r != KErrNone)
		return r;
	if (config.Length() != sizeof(TMidiConfig2))
		return KErrArgument;
	TMidiConfig2& bank = config();
	const TInt KPrograms = 128;
	switch (aMessage.iFunction) {
		case EChannelVolume:
		case EGetInstrument:
		case ESetInstrument:
			r = iPlayback->ChannelCommand(aMessage.iFunction, bank, iEvents, PositionL().Int64() / 5000);
			if (r != KErrNone || aMessage.iFunction == ESetInstrument)
				return r;
			break;
		case ENumberOfBanks:
			bank.iBanks = bank.iCustom ? 0 : 1;
			break;
		case EGetBankId:
			if (bank.iCustom || bank.iBankIndex != 0)
				return KErrArgument;
			bank.iBankId = 0;
			break;
		case ENumberOfInstruments:
			if (bank.iCustom || bank.iBankId != 0)
				return KErrNotFound;
			bank.iInstruments = KPrograms;
			break;
		case EGetInstrumentId:
			if (bank.iCustom || bank.iBankId != 0)
				return KErrNotFound;
			if (bank.iInstrumentIndex < 0 || bank.iInstrumentIndex >= KPrograms)
				return KErrArgument;
			bank.iInstrumentId = bank.iInstrumentIndex;
			break;
	}
	return aMessage.iMessage.Write(3, config);
}

void CMidiController::CustomCommand(TControllerMessage& aMessage) {
	if (iSendEvent) {
		aMessage.Complete(AudioCommand(aMessage));
		return;
	}
	if (aMessage.iInterface.iUid != 0x101f945c) {
		aMessage.Complete(KErrNotSupported);
		return;
	}
	TInt r = KErrNone;
	switch (aMessage.iFunction) {
		case ESendMessage:
			r = SendMessage(aMessage);
			break;
		case EMaxChannelVolume: {
			TPckgBuf<TMidiConfig2> config;
			config.FillZ(sizeof(TMidiConfig2));
			r = aMessage.iMessage.Write(3, config);
			break;
		}
		case ENumberOfBanks:
		case EGetBankId:
		case ENumberOfInstruments:
		case EGetInstrumentId:
		case EChannelVolume:
		case EGetInstrument:
		case ESetInstrument:
			r = BankCommand(aMessage);
			break;
		case EGetTempo:
		case EGetPitch:
		case EGetBalance:
		case EGetRepeats:
		case EGetVolume:
		case EMaxVolume: {
			TPckgBuf<TMidiConfig> config;
			config.FillZ(sizeof(TMidiConfig));
			if (aMessage.iFunction == EGetTempo)
				config().iTempo = iPlayback->Tempo(iEvents, iPosition) * 1000000;
			config().iPitch = iPlayback->iPitchCents;
			config().iRepeats = iPlayback->iRepeats;
			config().iBalance = iPlayback->iBalance;
			config().iVolume = iVolume;
			config().iMaxVolume = KMaxVolume;
			r = aMessage.iMessage.Write(3, config);
			break;
		}
		case EGetRate:
		case EGetMaxRate:
		case EGetMinRate: {
			TPckgBuf<TMidiConfig3> config;
			config.FillZ(sizeof(TMidiConfig3));
			config().iRate = iPlayback->iRate;
			config().iMinRate = KMidiMinRate;
			config().iMaxRate = KMidiMaxRate;
			r = aMessage.iMessage.Write(3, config);
			break;
		}
		case ESetRate:
		case ESetRepeats: {
			TPckgBuf<TMidiConfig3> config;
			r = aMessage.iMessage.Read(1, config);
			if (r != KErrNone)
				break;
			if (config.Length() != sizeof(TMidiConfig3)) {
				r = KErrArgument;
				break;
			}
			if (aMessage.iFunction == ESetRate) {
				r = iPlayback->SetRate(config().iRate);
			} else {
				r = iPlayback->SetRepeats(config().iRepeats, config().iTrailingSilence.Int64());
			}
			break;
		}
		case EStop:
		case ESetTempo:
		case ESetPitch:
		case ESetBalance:
		case ESetVolumeRamp:
		case ESetVolume: {
			TPckgBuf<TMidiConfig> config;
			r = aMessage.iMessage.Read(1, config);
			if (r != KErrNone)
				break;
			if (config.Length() != sizeof(TMidiConfig)) {
				r = KErrArgument;
				break;
			}
			if (aMessage.iFunction == ESetTempo) {
				r = iPlayback->SetTempo(config().iTempo);
				break;
			}
			if (aMessage.iFunction == ESetPitch) {
				r = iPlayback->SetPitch(config().iPitch);
				if (r == KErrNone)
					r = aMessage.iMessage.Write(3, config);
				break;
			}
			if (aMessage.iFunction == ESetBalance) {
				r = iPlayback->SetBalance(config().iBalance);
				break;
			}
			if (aMessage.iFunction == ESetVolumeRamp) {
				if (config().iRamp.Int64() < 0) {
					r = KErrArgument;
				} else {
					iRampUs = config().iRamp.Int64();
				}
				break;
			}
			if (aMessage.iFunction == EStop) {
				TInt64 fade = config().iFade.Int64();
				if (fade < 0) {
					r = KErrArgument;
					break;
				}
				if (fade && iPlayback->IsActive()) {
					iPosition = PositionL().Int64();
					r = iPlayback->FadeOut(fade);
					if (r == KErrNone)
						iFading = ETrue;
					if (r != KErrNotReady)
						break;
					r = KErrNone;
				}
				if (iState == EClosedEngaged)
					Notify(EFinished, EClosed, KErrNone);
				else
					StopL();
				break;
			}
			r = SetVolume(config().iVolume);
			break;
		}
		case EReceive:
			if (!iReceiver.IsNull()) {
				r = KErrInUse;
				break;
			}
			iReceiver = aMessage.iMessage;
			Deliver();
			return;
		case ERetrieve:
			if (!iQueue.Count()) {
				r = KErrNotReady;
				break;
			}
			r = aMessage.iMessage.Write(3, TPtrC8(reinterpret_cast<const TUint8*>(&iQueue[0]), KEventBytes));
			if (r == KErrNone)
				iQueue.Remove(0);
			break;
		case ECancel:
			if (!iReceiver.IsNull())
				iReceiver.Complete(KErrCancel);
			break;
		case EClose:
			iPlayback->Cancel();
			Notify(EClosedEvent, iState == EEngaged || iState == EPlaying ? EClosedEngaged : EClosed, KErrNone);
			break;
		default:
			r = KErrNotSupported;
	}
	aMessage.Complete(r);
}

struct TControllerProxy {
	TInt iUid;
	CBase* (*iFactory)();
};

extern "C" EXPORT_C const TControllerProxy* ImplementationGroupProxy(TInt& aCount) {
	static const TControllerProxy KProxy[] = {
		{ 0x10202702, CMidiController::NewL },
		{ TInt(0xe0008876), CMidiController::NewAudioL }
	};
	aCount = sizeof(KProxy) / sizeof(KProxy[0]);
	return KProxy;
}
