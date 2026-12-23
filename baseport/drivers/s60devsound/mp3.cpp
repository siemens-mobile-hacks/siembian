#include <e32base.h>

const TInt KMp3Controller = 0x101fafb7;
const TInt KControllerHandle = -2;
const TInt KControllerInterface = 0x101f4f47;
const TInt KPlaybackComplete = 0x101f7ea0;

enum TControllerCommand {
	EReset = 4,
	EPrime,
	EPlay,
	EPause,
	EStop,
	ESetPosition = 10
};

struct TControllerMessage {
	RMessagePtr2 iMessage;
	TInt iFunction;
	TInt iPadding[6];
	TUid iInterface;
	TInt iHandle;
	TInt iReserved[3];
	TBool iCompleted;
};

__ASSERT_COMPILE(sizeof(TControllerMessage) == 56);

struct TEvent {
	TUid iCategory;
	TInt iError;
	TInt iReserved;
};

class MEvents {
public:
	virtual TInt SendEventToClient(const TEvent& aEvent) = 0;
};

class CController : public CBase {
public:
	virtual void HandleRequestL(TControllerMessage& aMessage) = 0;
	TAny* iMetaData;
	TUid iDestructorKey;
	MEvents* iEventHandler;
	TAny* iObjects;
	TAny* iParsers;
};

__ASSERT_COMPILE(sizeof(CController) == 24);

class CAudioController : public CController {
public:
	virtual void AddDataSourceL(TAny*) = 0;
	virtual void AddDataSinkL(TAny*) = 0;
	virtual void RemoveDataSourceL(TAny*) = 0;
	virtual void RemoveDataSinkL(TAny*) = 0;
	virtual void ResetL() = 0;
	virtual void PrimeL() = 0;
	virtual void PrimeL(TControllerMessage&) = 0;
	virtual void PlayL() = 0;
	virtual void PlayL(TControllerMessage&) = 0;
	virtual void PauseL() = 0;
	virtual void PauseL(TControllerMessage&) = 0;
	virtual void StopL() = 0;
	virtual void StopL(TControllerMessage&) = 0;
	virtual TTimeIntervalMicroSeconds PositionL() const = 0;
	virtual void SetPositionL(const TTimeIntervalMicroSeconds& aPosition) = 0;
	virtual TTimeIntervalMicroSeconds DurationL() const = 0;
};

struct TProxy {
	TInt iUid;
	CController* (*iFactory)();
};

class CMp3Controller : public CController, public MEvents {
public:
	static CController* NewL();
	~CMp3Controller();
	void HandleRequestL(TControllerMessage& aMessage);
	TInt SendEventToClient(const TEvent& aEvent);
private:
	typedef void (*TDestroy)(CController*);
	RLibrary iFramework;
	RLibrary iPlugin;
	TDestroy iDestroy;
	CAudioController* iPlayer;
	TBool iPlaying;
};

CController* CMp3Controller::NewL() {
	CMp3Controller* self = new(ELeave) CMp3Controller;
	CleanupStack::PushL(self);
	User::LeaveIfError(self->iFramework.Load(_L("MMFControllerFramework.dll")));
	self->iDestroy = reinterpret_cast<TDestroy>(self->iFramework.Lookup(35));
	if (!self->iDestroy)
		User::Leave(KErrNotSupported);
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
	if (iDestroy)
		iDestroy(this);
	iPlugin.Close();
	iFramework.Close();
}

TInt CMp3Controller::SendEventToClient(const TEvent& aEvent) {
	if (aEvent.iCategory.iUid != KPlaybackComplete)
		return iEventHandler->SendEventToClient(aEvent);
	TEvent event = aEvent;
	if (iPlaying && event.iError == KErrDisconnected)
		event.iError = KErrDied;
	iPlaying = EFalse;
	return iEventHandler->SendEventToClient(event);
}

void CMp3Controller::HandleRequestL(TControllerMessage& aMessage) {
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
