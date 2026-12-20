#include <e32debug.h>
#include "ecam.h"

class TObserver : public MCameraObserver {
public:
	void ReserveComplete(TInt aError) {
		RDebug::Printf("ECam reserve %d", aError);
		iResult = aError;
		CActiveScheduler::Stop();
	}
	void PowerOnComplete(TInt aError) {
		RDebug::Printf("ECam power %d", aError);
		iResult = aError;
		CActiveScheduler::Stop();
	}
	void ViewFinderFrameReady(CFbsBitmap& aBitmap) {
		iCamera->StopViewFinder();
		iLock(&aBitmap, ETrue);
		const TUint16* data = iAddress(&aBitmap);
		RDebug::Printf("ECam RGB565 %04x %04x %04x", data[40], data[120], data[200]);
		iResult = (data[40] & 0xf800) > 0xa000 && (data[120] & 0x7e0) > 0x500 && (data[200] & 31) > 20 ?
			KErrNone : KErrCorrupt;
		iUnlock(&aBitmap, ETrue);
		CActiveScheduler::Stop();
	}
	void ImageReady(CFbsBitmap*, HBufC8* aData, TInt aError) {
		iResult = aError;
		if (aData) {
			RDebug::Printf("ECam JPEG %d", aData->Length());
			for (TInt i = 0; i < aData->Length(); i += 48) {
				TBuf8<100> line;
				for (TInt j = i; j < Min(i + 48, aData->Length()); ++j)
					line.AppendNumFixedWidth((*aData)[j], EHex, 2);
				line.Append(0);
				RDebug::Printf("JPG %s", line.Ptr());
			}
			delete aData;
		} else if (!aError) {
			iResult = KErrCorrupt;
		}
		CActiveScheduler::Stop();
	}
	void FrameBufferReady(MFrameBuffer* aBuffer, TInt aError) {
		iResult = aError;
		if (aBuffer) {
			TRAP(iResult, CheckFrameL(*aBuffer));
			if (!iResult && iRecorder->BuffersInUse() == 2 && iFrames == 1) {
				iHeld = aBuffer;
				return;
			}
			if (iHeld) {
				if (iHeld == aBuffer || iHeld->iIndexOfFirstFrameInBuffer != 0)
					iResult = KErrCorrupt;
				iHeld->Release();
				iHeld = NULL;
			}
			if (iFrames == 3)
				iRecorder->StopVideoCapture();
			aBuffer->Release();
		}
		if (iResult || iFrames == 3)
			CActiveScheduler::Stop();
	}
	void CheckFrameL(MFrameBuffer& aFrame) {
		TDesC8* frame = aFrame.DataL(0);
		if (aFrame.iIndexOfFirstFrameInBuffer != iFrames || frame->Length() != iFrameBytes)
			User::Leave(KErrCorrupt);
		if (aFrame.iElapsedTime.Int64() <= iLastFrame)
			User::Leave(KErrCorrupt);
		iLastFrame = aFrame.iElapsedTime.Int64();
		++iFrames;
		RDebug::Printf("ECam frame %d at %d", iFrames, TInt(aFrame.iElapsedTime.Int64()));
	}
	void WaitL() {
		CActiveScheduler::Start();
		User::LeaveIfError(iResult);
	}
	TInt iResult;
	TInt iFrames;
	TInt iFrameBytes;
	TInt64 iLastFrame;
	CCamera* iCamera;
	CCamera* iRecorder;
	MFrameBuffer* iHeld;
	typedef void (*TLock)(CFbsBitmap*, TBool);
	typedef TUint16* (*TAddress)(CFbsBitmap*);
	TLock iLock;
	TLock iUnlock;
	TAddress iAddress;
};

class TViewFinder : public MCameraObserver2 {
public:
	void HandleEvent(const TECAMEvent& aEvent) {
		iEvent = aEvent.iEventType.iUid;
		iResult = aEvent.iErrorCode;
		CActiveScheduler::Stop();
	}
	void ViewFinderReady(MCameraBuffer& aFrame, TInt aError) {
		iResult = aError;
		if (!aError && (aFrame.NumFrames() != 1 || aFrame.FrameSize(0) != 115200))
			iResult = KErrCorrupt;
		iCamera->StopViewFinder();
		aFrame.Release();
		CActiveScheduler::Stop();
	}
	void ImageBufferReady(MCameraBuffer& aFrame, TInt aError) {
		iResult = aError;
		if (!aError && aFrame.FrameSize(0) != 460800)
			iResult = KErrCorrupt;
		aFrame.Release();
		CActiveScheduler::Stop();
	}
	void VideoBufferReady(MCameraBuffer& aFrame, TInt) {
		iResult = KErrCorrupt;
		aFrame.Release();
		CActiveScheduler::Stop();
	}
	void WaitL(TInt aEvent = 0) {
		iEvent = 0;
		CActiveScheduler::Start();
		User::LeaveIfError(iResult);
		if (iEvent != aEvent)
			User::Leave(KErrCorrupt);
	}
	CCamera* iCamera;
	TInt iEvent;
	TInt iResult;
};

static void TestL() {
	CActiveScheduler* scheduler = new(ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	TObserver observer;
	CCamera* camera = CCamera::NewL(observer, 0);
	CleanupStack::PushL(camera);
	camera->Reserve();
	observer.WaitL();
	camera->PowerOn();
	observer.WaitL();
	RLibrary fbs;
	User::LeaveIfError(fbs.Load(_L("fbscli.dll")));
	CleanupClosePushL(fbs);
	typedef TInt (*TStartup)();
	TStartup startup = reinterpret_cast<TStartup>(fbs.Lookup(1));
	observer.iCamera = camera;
	observer.iLock = reinterpret_cast<TObserver::TLock>(fbs.Lookup(133));
	observer.iUnlock = reinterpret_cast<TObserver::TLock>(fbs.Lookup(107));
	observer.iAddress = reinterpret_cast<TObserver::TAddress>(fbs.Lookup(108));
	if (!startup || !observer.iLock || !observer.iUnlock || !observer.iAddress)
		User::Leave(KErrNotSupported);
	TInt r = startup();
	RDebug::Printf("ECam FBS %d", r);
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	TSize preview(320, 240);
	camera->StartViewFinderBitmapsL(preview);
	observer.WaitL();
	CleanupStack::PopAndDestroy(&fbs);
	camera->PrepareImageCaptureL(CCamera::EFormatJpeg, 2);
	camera->CaptureImage();
	observer.WaitL();
	CCamera* recorder = CCamera::NewDuplicateL(observer, camera->Handle());
	CleanupStack::PushL(recorder);
	observer.iRecorder = recorder;
	observer.iHeld = NULL;
	static const TInt frameBytes[] = { 115200, 38016, 18432 };
	for (TInt index = 0; index < 3; ++index) {
		observer.iFrames = 0;
		observer.iLastFrame = 0;
		observer.iFrameBytes = frameBytes[index];
		recorder->PrepareVideoCaptureL(CCamera::EFormatYUV420Planar, index, 0, index == 2 ? 2 : 1, 1);
		recorder->StartVideoCapture();
		observer.WaitL();
	}
	CleanupStack::PopAndDestroy(recorder);
	camera->PowerOff();
	camera->Release();
	CleanupStack::PopAndDestroy(camera);
	TViewFinder view;
	TRAPD(invalid, delete CCamera::NewDuplicateL(view, 0));
	if (invalid != KErrNotFound)
		User::Leave(KErrCorrupt);
	view.iCamera = CCamera::NewL(view, 0, 0);
	CleanupStack::PushL(view.iCamera);
	view.iCamera->Reserve();
	view.WaitL(0x101f7d3b);
	view.iCamera->PowerOn();
	view.WaitL(0x101f7d3c);
	TSize size(320, 240);
	view.iCamera->StartViewFinderL(CCamera::EFormatYUV420Planar, size);
	view.iCamera->StopViewFinder();
	view.iCamera->StartViewFinderL(CCamera::EFormatYUV420Planar, size);
	view.WaitL();
	view.iCamera->PrepareImageCaptureL(CCamera::EFormatYUV420Planar, 2);
	view.iCamera->CaptureImage();
	view.iCamera->CancelCaptureImage();
	view.iCamera->PrepareImageCaptureL(CCamera::EFormatYUV420Planar, 1);
	view.iCamera->CaptureImage();
	view.WaitL();
	view.iCamera->PowerOff();
	view.iCamera->PowerOn();
	view.WaitL(0x101f7d3c);
	view.iCamera->Release();
	CleanupStack::PopAndDestroy(view.iCamera);
	RDebug::Printf("ECam observer2 OK");
	CActiveScheduler::Install(NULL);
	CleanupStack::PopAndDestroy(scheduler);
}

GLDEF_C TInt E32Main() {
	RDebug::Printf("ECam start");
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	RDebug::Printf("ECam result %d", r);
	return r;
}
