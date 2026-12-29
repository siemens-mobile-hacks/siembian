#include "mmfcontroller.h"

const TInt KMp3Controller = 0x101fafb7;
const TInt KControllerHandle = -2;
const TInt KControllerInterface = 0x101f4f47;

enum TControllerCommand {
	EReset = 4,
	EPrime,
	EPlay,
	EPause,
	EStop,
	ESetPosition = 10
};

class CAudioController : public CMMFController {
public:
	virtual void AddDataSourceL(TAny*) = 0;
	virtual void AddDataSinkL(TAny*) = 0;
	virtual void RemoveDataSourceL(TAny*) = 0;
	virtual void RemoveDataSinkL(TAny*) = 0;
	virtual void ResetL() = 0;
	virtual void PrimeL() = 0;
	virtual void PrimeL(TMMFMessage&) = 0;
	virtual void PlayL() = 0;
	virtual void PlayL(TMMFMessage&) = 0;
	virtual void PauseL() = 0;
	virtual void PauseL(TMMFMessage&) = 0;
	virtual void StopL() = 0;
	virtual void StopL(TMMFMessage&) = 0;
	virtual TTimeIntervalMicroSeconds PositionL() const = 0;
	virtual void SetPositionL(const TTimeIntervalMicroSeconds& aPosition) = 0;
	virtual TTimeIntervalMicroSeconds DurationL() const = 0;
};

struct TProxy {
	TInt iUid;
	CMMFController* (*iFactory)();
};

class CMp3Controller : public CMMFController, public MAsyncEventHandler {
public:
	static CMMFController* NewL();
	~CMp3Controller();
	void HandleRequestL(TMMFMessage& aMessage);
	TInt SendEventToClient(const TMMFEvent& aEvent);
private:
	RLibrary iPlugin;
	CAudioController* iPlayer;
	TBool iPlaying;
};

CMMFController* CMp3Controller::NewL() {
	CMp3Controller* self = new(ELeave) CMp3Controller;
	CleanupStack::PushL(self);
	User::LeaveIfError(self->iPlugin.Load(_L("NokiaMp3Controller.dll")));
	typedef const TProxy* (*TGroup)(TInt&);
	TGroup group = reinterpret_cast<TGroup>(self->iPlugin.Lookup(1));
	if (!group)
		User::Leave(KErrNotSupported);
	TInt count = 0;
	const TProxy* proxy = group(count);
	if (count != 1 || !proxy || proxy->iUid != KMp3Controller || !proxy->iFactory)
		User::Leave(KErrNotSupported);
	self->iPlayer = static_cast<CAudioController*>(proxy->iFactory());
	self->iPlayer->iEventHandler = self;
	CleanupStack::Pop(self);
	return self;
}

CMp3Controller::~CMp3Controller() {
	delete iPlayer;
	iPlugin.Close();
}

TInt CMp3Controller::SendEventToClient(const TMMFEvent& aEvent) {
	if (aEvent.iEventType.iUid != KMMFEventCategoryPlaybackComplete)
		return iEventHandler->SendEventToClient(aEvent);
	TMMFEvent event = aEvent;
	if (iPlaying && event.iErrorCode == KErrDisconnected)
		event.iErrorCode = KErrDied;
	iPlaying = EFalse;
	return iEventHandler->SendEventToClient(event);
}

void CMp3Controller::HandleRequestL(TMMFMessage& aMessage) {
	if (!iPlayer->iObjects) {
		iPlayer->iObjects = iObjects;
		iObjects = NULL;
	}
	if (aMessage.iHandle != KControllerHandle || aMessage.iInterface.iUid != KControllerInterface) {
		iPlayer->HandleRequestL(aMessage);
		return;
	}
	if (aMessage.iFunction == ESetPosition && iPlaying) {
		TPckgBuf<TTimeIntervalMicroSeconds> position;
		aMessage.iMessage.ReadL(1, position);
		if (position.Length() != position.MaxLength() || position().Int64() < 0 || position() > iPlayer->DurationL())
			User::Leave(KErrArgument);
		iPlayer->PauseL();
		iPlaying = EFalse;
		iPlayer->SetPositionL(position());
		iPlayer->PlayL();
		iPlaying = ETrue;
		aMessage.iMessage.Complete(KErrNone);
		aMessage.iCompleted = ETrue;
		return;
	}
	iPlayer->HandleRequestL(aMessage);
	switch (aMessage.iFunction) {
		case EPlay:
			iPlaying = ETrue;
			break;
		case EReset:
		case EPrime:
		case EPause:
		case EStop:
			iPlaying = EFalse;
			break;
	}
}

extern "C" EXPORT_C const TProxy* ImplementationGroupProxy(TInt& aCount) {
	static const TProxy KProxy = { KMp3Controller, CMp3Controller::NewL };
	aCount = 1;
	return &KProxy;
}
