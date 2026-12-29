#include <kernel/kern_priv.h>
#include <camera_hardware.h>
#include "camera.h"

static const TCameraFrameSize KFormats[] = {
	{ 320, 240 },
	{ 640, 480 },
	{ 1280, 1024 }
};

class DCameraDevice;

class DCameraChannel : public DLogicalChannel {
public:
	explicit DCameraChannel(DCameraDevice& aDevice);
	~DCameraChannel();
	TInt DoCreate(TInt, const TDesC8*, const TVersion& aVersion);
	void HandleMsg(TMessageBase* aMessage);
private:
	enum TState {
		EOff,
		EPowering,
		EClocking,
		EInitializing,
		EReady,
		ECapturing
	};

	TInt StartCapture(TInt aSize);
	TInt Start(TInt aRequest, TAny* aBuffer, TInt aSize);
	static void Timer(TAny* aSelf);
	static void Frame(TAny* aSelf);
	void Finish(TInt aResult);
	TInt Reserve(TInt aHandle);
	void Detach();
	void Deliver(const TDesC8& aFrame, TInt aResult);
	void PowerOff();

	DThread* iClient;
	DCameraDevice& iCamera;
	DCameraChannel* iOwner;
	DCameraChannel* iPeer;
	TInt iHandle;
	TInt iSize;
	TDfc iTimerDfc;
	TDfc iFrameDfc;
	NTimer iTimer;
	TState iState;
	TRequestStatus* iStatus;
	TAny* iOutput;
	TBool iColorBars;
};

class DCameraDevice : public DLogicalDevice {
public:
	TDynamicDfcQue* iQueue;
	DCameraChannel* iOwner;
	DCameraBoard* iBoard;
	DCameraPort* iPort;

	~DCameraDevice() {
		delete iPort;
		delete iBoard;
		if (iQueue)
			iQueue->Destroy();
	}
	TInt Install() {
		iBoard = DCameraBoard::New();
		iPort = DCameraPort::New();
		if (!iBoard || !iPort)
			return KErrNoMemory;
		TInt r = Kern::DynamicDfcQCreate(iQueue, 24, KCameraDevice);
		if (r != KErrNone)
			return r;
		iVersion = TVersion(1, 0, 0);
		return SetName(&KCameraDevice);
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Create(DLogicalChannelBase*& aChannel) {
		aChannel = new DCameraChannel(*this);
		return aChannel ? KErrNone : KErrNoMemory;
	}
};

DCameraChannel::DCameraChannel(DCameraDevice& aDevice)
	: iClient(&Kern::CurrentThread()), iCamera(aDevice), iTimerDfc(Timer, this, 1), iFrameDfc(Frame, this, 1) {
	iClient->Open();
}

DCameraChannel::~DCameraChannel() {
	iClient->Close(NULL);
}

TInt DCameraChannel::DoCreate(TInt, const TDesC8*, const TVersion& aVersion) {
	if (!Kern::CurrentThreadHasCapability(ECapabilityUserEnvironment, __PLATSEC_DIAGNOSTIC_STRING("SgCamera")))
		return KErrPermissionDenied;
	if (!iDevice->QueryVersionSupported(aVersion))
		return KErrNotSupported;
	iTimerDfc.SetDfcQ(iCamera.iQueue);
	iFrameDfc.SetDfcQ(iCamera.iQueue);
	SetDfcQ(iCamera.iQueue);
	iMsgQ.Receive();
	return KErrNone;
}

TInt DCameraChannel::Reserve(TInt aHandle) {
	if (iOwner)
		return KErrAlreadyExists;
	if (!aHandle) {
		if (iCamera.iOwner)
			return KErrInUse;
		iOwner = this;
		iCamera.iOwner = this;
		iHandle = (Kern::Random() & KMaxTInt) | 1;
		return KErrNone;
	}
	DCameraChannel* owner = iCamera.iOwner;
	if (!owner || aHandle != owner->iHandle)
		return KErrNotFound;
	if (owner->iPeer)
		return KErrInUse;
	if (owner->iState != EReady && owner->iState != ECapturing)
		return KErrNotReady;
	iOwner = owner;
	owner->iPeer = this;
	return KErrNone;
}

void DCameraChannel::Detach() {
	if (iOwner == this) {
		Finish(KErrCancel);
		if (iPeer) {
			iPeer->iOwner = NULL;
			iPeer = NULL;
		}
		iCamera.iOwner = NULL;
	} else if (iOwner) {
		if (iStatus)
			Kern::RequestComplete(iClient, iStatus, KErrCancel);
		iOwner->iPeer = NULL;
	}
	iOwner = NULL;
}

void DCameraChannel::HandleMsg(TMessageBase* aMessage) {
	TThreadMessage& msg = *static_cast<TThreadMessage*>(aMessage);
	TInt id = msg.iValue;
	if (id == TInt(ECloseMsg)) {
		Detach();
		msg.Complete(KErrNone, EFalse);
		return;
	}
	if (msg.Client() != iClient) {
		msg.Complete(KErrAccessDenied, ETrue);
		return;
	}
	if (id == ECameraReserve) {
		msg.Complete(Reserve(msg.Int0()), ETrue);
		return;
	}
	if (id == ECameraHandle) {
		msg.Complete(iOwner ? iOwner->iHandle : KErrNotReady, ETrue);
		return;
	}
	if (id == ECameraPowerOff || id == KMaxTInt) {
		TBool starting = iState == EPowering || iState == EClocking || iState == EInitializing;
		if (iOwner == this && (id == ECameraPowerOff || starting)) {
			Finish(KErrCancel);
		} else if (iStatus) {
			Kern::RequestComplete(iClient, iStatus, KErrCancel);
		}
	} else if (id < 0) {
		TRequestStatus* status = static_cast<TRequestStatus*>(msg.Ptr0());
		TInt r = iStatus ? KErrInUse : Start(~id, msg.Ptr1(), msg.Int2());
		if (r == KErrNone) {
			iStatus = status;
		} else {
			Kern::RequestComplete(iClient, status, r);
		}
	} else {
		msg.Complete(KErrNotSupported, ETrue);
		return;
	}
	msg.Complete(KErrNone, ETrue);
}

TInt DCameraChannel::Start(TInt aRequest, TAny* aBuffer, TInt aSize) {
	if (!iOwner)
		return KErrNotReady;
	if (aRequest == ECameraPowerOn) {
		if (iOwner != this)
			return KErrInUse;
		if (iState != EOff)
			return KErrAlreadyExists;
		TInt settle;
		TInt r = iCamera.iBoard->PowerOn(settle);
		if (r != KErrNone)
			return r;
		iColorBars = aSize != 0;
		iState = EPowering;
		r = iTimer.OneShot(NKern::TimerTicks(settle), iTimerDfc);
		if (r != KErrNone)
			PowerOff();
		return r;
	}
	if (aRequest != ECameraCapture)
		return KErrNotSupported;
	if (iOwner->iState != EReady && iOwner->iState != ECapturing)
		return KErrNotReady;
	if (aSize < ECameraQvga || aSize > ECameraSxga)
		return KErrArgument;
	const TCameraFrameSize& format = KFormats[aSize];
	TInt capacity = Kern::ThreadGetDesMaxLength(iClient, aBuffer);
	if (capacity < 0)
		return capacity;
	if (capacity < format.iWidth * format.iHeight * 3 / 2)
		return KErrOverflow;

	iOutput = aBuffer;
	if (iOwner->iState == ECapturing)
		return iOwner->iSize == aSize ? KErrNone : KErrInUse;
	return iOwner->StartCapture(aSize);
}

TInt DCameraChannel::StartCapture(TInt aSize) {
	TInt r = iTimer.OneShot(NKern::TimerTicks(2000), iTimerDfc);
	if (r != KErrNone)
		return r;
	r = iCamera.iPort->Capture(KFormats[aSize], iCamera.iBoard->Sensor().FrameSize());
	if (r != KErrNone) {
		iTimer.Cancel();
		iTimerDfc.Cancel();
		return r;
	}
	iSize = aSize;
	iState = ECapturing;
	return KErrNone;
}

void DCameraChannel::Timer(TAny* aSelf) {
	DCameraChannel& self = *static_cast<DCameraChannel*>(aSelf);
	DCameraBoard& board = *self.iCamera.iBoard;
	TInt delay = 0;
	TInt r = KErrNone;
	if (self.iState == ECapturing) {
		r = KErrTimedOut;
	} else if (self.iState == EPowering) {
		r = board.StartClock(delay);
		if (r == KErrNone)
			self.iState = EClocking;
	} else {
		if (self.iState == EClocking) {
			r = board.Sensor().StartSetup(board);
			self.iState = EInitializing;
		}
		if (r == KErrNone)
			r = board.Sensor().ContinueSetup(board, delay);
		if (r == KErrNone && !delay && self.iColorBars)
			r = board.Sensor().ShowColorBars(board);
		if (r == KErrNone && !delay) {
			NKern::ThreadEnterCS();
			r = self.iCamera.iPort->Open(self.iFrameDfc);
			NKern::ThreadLeaveCS();
			if (r == KErrNone)
				self.iState = EReady;
		}
	}
	if (r == KErrNone && delay)
		r = self.iTimer.OneShot(NKern::TimerTicks(delay), self.iTimerDfc);
	if (r != KErrNone || !delay)
		self.Finish(r);
}

void DCameraChannel::Frame(TAny* aSelf) {
	DCameraChannel& self = *static_cast<DCameraChannel*>(aSelf);
	TPtrC8 frame;
	TInt r = self.iCamera.iPort->Result(frame);
	self.iTimer.Cancel();
	self.iTimerDfc.Cancel();
	self.iState = EReady;
	self.Deliver(frame, r);
	if (self.iPeer)
		self.iPeer->Deliver(frame, r);
}

void DCameraChannel::Deliver(const TDesC8& aFrame, TInt aResult) {
	if (!iStatus)
		return;
	if (aResult == KErrNone)
		aResult = Kern::ThreadDesWrite(iClient, iOutput, aFrame, 0, KChunkShiftBy0, NULL);
	Kern::RequestComplete(iClient, iStatus, aResult);
}

void DCameraChannel::Finish(TInt aResult) {
	iTimer.Cancel();
	iTimerDfc.Cancel();
	if (iState != EReady || aResult == KErrCancel)
		PowerOff();
	if (iStatus)
		Kern::RequestComplete(iClient, iStatus, aResult);
	if (iPeer && iPeer->iStatus)
		Kern::RequestComplete(iPeer->iClient, iPeer->iStatus, aResult);
}

void DCameraChannel::PowerOff() {
	if (iState == EOff)
		return;
	iCamera.iPort->Stop();
	iCamera.iBoard->PowerOff();
	iCamera.iPort->Close();
	iState = EOff;
}

DECLARE_STANDARD_LDD() {
	return new DCameraDevice;
}
