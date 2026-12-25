#include "ecam.h"
#include "camera.h"
#include "colorbars.h"
#include "tap.h"

const TInt KReserved = 0x101F7D3B;
const TInt KPowered = 0x101F7D3C;
const TInt KVideoFrames = 6;

struct TPicture {
	TInt iWidth;
	TInt iHeight;
	const char* iName;
};

struct TVideo {
	TInt iWidth;
	TInt iHeight;
	const char* iName;
	const char* iPictureName;
};

static const TPicture KImages[] = {
	{ 1280, 1024, "a JPEG of 1280x1024" },
	{ 640, 480, "a JPEG of 640x480" },
	{ 320, 240, "a JPEG of 320x240" }
};
static const TVideo KVideos[] = {
	{ 320, 240, "video of 320x240", "video of 320x240 shows the test picture" },
	{ 176, 144, "video of 176x144", "video of 176x144 shows the test picture" },
	{ 128, 96, "video of 128x96", "video of 128x96 shows the test picture" }
};
const TInt KVideoCount = sizeof(KVideos) / sizeof(KVideos[0]);

static TInt FrameBytes(const TSize& aSize) {
	return aSize.iWidth * aSize.iHeight * 3 / 2;
}

class TCameraUser : public MCameraObserver2 {
public:
	TCameraUser() : iCamera(NULL), iBuffer(NULL), iHeld(NULL), iEvent(0), iResult(KErrNone),
		iFrames(0), iFramesWithBars(0), iLastUs(-1) {
	}
	void HandleEvent(const TECAMEvent& aEvent) {
		iEvent = aEvent.iEventType.iUid;
		iResult = aEvent.iErrorCode;
		CActiveScheduler::Stop();
	}
	void ViewFinderReady(MCameraBuffer& aBuffer, TInt aError) {
		TakeBuffer(aBuffer, aError);
	}
	void ImageBufferReady(MCameraBuffer& aBuffer, TInt aError) {
		TakeBuffer(aBuffer, aError);
	}
	void VideoBufferReady(MCameraBuffer& aBuffer, TInt aError);
	TInt WaitForEvent(TInt aEvent);
	TInt WaitForBuffer();
	void ReleaseBuffer();
	TInt RecordVideoL(TInt aIndex);

	CCamera* iCamera;
	MCameraBuffer* iBuffer;
	MCameraBuffer* iHeld;
	TInt iEvent;
	TInt iResult;
	TInt iFrames;
	TInt iFramesWithBars;
	TSize iFrameSize;
	TInt64 iLastUs;

private:
	void TakeBuffer(MCameraBuffer& aBuffer, TInt aError) {
		iBuffer = &aBuffer;
		iResult = aError;
		CActiveScheduler::Stop();
	}
};

// Every frame stays with the user until the next one arrives, so the camera has to use both buffers.
void TCameraUser::VideoBufferReady(MCameraBuffer& aBuffer, TInt aError) {
	iResult = aError;
	if (aError == KErrNone) {
		TInt64 timeUs = aBuffer.iElapsedTime.Int64();
		if (aBuffer.iIndexOfFirstFrameInBuffer != iFrames || aBuffer.FrameSize(0) != FrameBytes(iFrameSize) ||
				&aBuffer == iHeld || timeUs <= iLastUs) {
			iResult = KErrCorrupt;
		} else {
			const TDesC8& frame = *aBuffer.DataL(0);
			if (ColorBars::AreShown(frame, iFrameSize) && ColorBars::CountShifted(frame, iFrameSize) == 0)
				++iFramesWithBars;
		}
		iLastUs = timeUs;
		++iFrames;
	}
	MCameraBuffer* previous = iHeld;
	iHeld = &aBuffer;
	if (iResult != KErrNone || iFrames == KVideoFrames) {
		iCamera->StopVideoCapture();
		iHeld = NULL;
		aBuffer.Release();
		CActiveScheduler::Stop();
	}
	if (previous)
		previous->Release();
}

TInt TCameraUser::WaitForEvent(TInt aEvent) {
	iEvent = 0;
	CActiveScheduler::Start();
	return iEvent == aEvent ? iResult : KErrCorrupt;
}

// Returns the size of the data or an error.
TInt TCameraUser::WaitForBuffer() {
	iBuffer = NULL;
	CActiveScheduler::Start();
	if (!iBuffer)
		return KErrCorrupt;
	return iResult == KErrNone ? iBuffer->FrameSize(0) : iResult;
}

void TCameraUser::ReleaseBuffer() {
	if (iBuffer)
		iBuffer->Release();
}

TInt TCameraUser::RecordVideoL(TInt aIndex) {
	iFrames = 0;
	iFramesWithBars = 0;
	iLastUs = -1;
	iFrameSize.SetSize(KVideos[aIndex].iWidth, KVideos[aIndex].iHeight);
	iCamera->PrepareVideoCaptureL(CCamera::EFormatYUV420Planar, aIndex, 0, 2, 1);
	iCamera->StartVideoCapture();
	CActiveScheduler::Start();
	return iResult == KErrNone ? iFrames : iResult;
}

static TInt TurnOn(TCameraUser& aUser) {
	aUser.iCamera->Reserve();
	TInt r = aUser.WaitForEvent(KReserved);
	if (r != KErrNone)
		return r;
	aUser.iCamera->PowerOn();
	return aUser.WaitForEvent(KPowered);
}

static TSize ReadJpegSize(const TDesC8& aJpeg) {
	const TUint8 KStartOfFrame = 0xC0;
	TInt length = aJpeg.Length();
	if (length < 4 || aJpeg[0] != 0xFF || aJpeg[1] != 0xD8 || aJpeg[length - 2] != 0xFF || aJpeg[length - 1] != 0xD9)
		return TSize(0, 0);
	for (TInt i = 2; i + 9 <= length && aJpeg[i] == 0xFF; i += 2 + ((aJpeg[i + 2] << 8) | aJpeg[i + 3])) {
		if (aJpeg[i + 1] == KStartOfFrame)
			return TSize((aJpeg[i + 7] << 8) | aJpeg[i + 8], (aJpeg[i + 5] << 8) | aJpeg[i + 6]);
	}
	return TSize(0, 0);
}

static void TestOwnerL(TCameraUser& aUser) {
	TRAPD(r, delete CCamera::NewL(aUser, 1, 0));
	Tap::Equal(r, KErrNotFound, "the phone has one camera");
	TRAP(r, delete CCamera::NewDuplicateL(aUser, 0));
	Tap::Equal(r, KErrNotFound, "no second client without a handle");

	aUser.iCamera->PowerOn();
	Tap::Equal(aUser.WaitForEvent(KPowered), KErrNotReady, "no power without a reservation");
	Tap::Equal(TurnOn(aUser), KErrNone, "reserve the camera and switch it on");

	TCameraUser other;
	other.iCamera = CCamera::NewL(other, 0, 0);
	other.iCamera->Reserve();
	Tap::Equal(other.WaitForEvent(KReserved), KErrInUse, "the camera has one owner");
	delete other.iCamera;
}

static void TestViewFinderL(TCameraUser& aUser) {
	TSize size(320, 240);
	aUser.iCamera->StartViewFinderL(CCamera::EFormatYUV420Planar, size);
	Tap::Equal(aUser.WaitForBuffer(), FrameBytes(size), "a frame of the view finder");
	aUser.ReleaseBuffer();
	Tap::Equal(aUser.WaitForBuffer(), FrameBytes(size), "the next frame follows the release of the buffer");
	aUser.iCamera->StopViewFinder();
	aUser.ReleaseBuffer();
	aUser.iCamera->StartViewFinderL(CCamera::EFormatYUV420Planar, size);
	aUser.iCamera->StopViewFinder();
	aUser.iCamera->StartViewFinderL(CCamera::EFormatYUV420Planar, size);
	Tap::Equal(aUser.WaitForBuffer(), FrameBytes(size), "stop and start the view finder at once");
	aUser.iCamera->StopViewFinder();
	aUser.ReleaseBuffer();
}

static void TestImagesL(TCameraUser& aUser) {
	for (TUint i = 0; i < sizeof(KImages) / sizeof(KImages[0]); ++i) {
		const TPicture& picture = KImages[i];
		aUser.iCamera->PrepareImageCaptureL(CCamera::EFormatJpeg, i);
		aUser.iCamera->CaptureImage();
		TInt r = aUser.WaitForBuffer();
		TSize size(0, 0);
		if (r >= 0)
			size = ReadJpegSize(*aUser.iBuffer->DataL(0));
		TBool passed = size == TSize(picture.iWidth, picture.iHeight);
		Tap::Check(passed, picture.iName);
		if (!passed)
			Tap::Print("    # result %d, size %dx%d\n", r, size.iWidth, size.iHeight);
		aUser.ReleaseBuffer();
	}

	aUser.iCamera->PrepareImageCaptureL(CCamera::EFormatYUV420Planar, 2);
	aUser.iCamera->CaptureImage();
	aUser.iCamera->CancelCaptureImage();
	aUser.iCamera->PrepareImageCaptureL(CCamera::EFormatYUV420Planar, 1);
	aUser.iCamera->CaptureImage();
	Tap::Equal(aUser.WaitForBuffer(), FrameBytes(TSize(640, 480)),
		"a cancelled image does not come instead of the next one");
	aUser.ReleaseBuffer();
}

static void TestVideoL(TCameraUser& aUser) {
	for (TInt i = 0; i < KVideoCount; ++i)
		Tap::Equal(aUser.RecordVideoL(i), KVideoFrames, KVideos[i].iName);
}

static void TestReleaseL(TCameraUser& aUser) {
	aUser.iCamera->PowerOff();
	aUser.iCamera->CaptureImage();
	Tap::Equal(aUser.WaitForBuffer(), KErrNotReady, "no image without power");
	aUser.iCamera->PowerOn();
	Tap::Equal(aUser.WaitForEvent(KPowered), KErrNone, "switch the camera on again");
	aUser.iCamera->Release();

	TCameraUser other;
	other.iCamera = CCamera::NewL(other, 0, 0);
	Tap::Equal(TurnOn(other), KErrNone, "a released camera is free for the next user");
	delete other.iCamera;
}

// The class has no test picture, so another client of the driver switches it on.
static void TestDuplicateL() {
	RSgCamera owner;
	TInt r = owner.Open();
	if (r == KErrNone) {
		TRequestStatus status;
		owner.PowerOn(status, ETrue);
		User::WaitForRequest(status);
		r = status.Int();
	}
	Tap::Equal(r, KErrNone, "another client switches the test picture on");
	if (r == KErrNone) {
		TCameraUser user;
		user.iCamera = CCamera::NewDuplicateL(user, owner.CameraHandle());
		for (TInt i = 0; i < KVideoCount; ++i) {
			user.RecordVideoL(i);
			Tap::Equal(user.iFramesWithBars, KVideoFrames, KVideos[i].iPictureName);
		}
		delete user.iCamera;
	}
	owner.Close();
}

static void TestCameraL() {
	CActiveScheduler* scheduler = new(ELeave) CActiveScheduler;
	CActiveScheduler::Install(scheduler);
	TCameraUser user;
	user.iCamera = CCamera::NewL(user, 0, 0);
	TestOwnerL(user);
	TestViewFinderL(user);
	TestImagesL(user);
	TestVideoL(user);
	TestReleaseL(user);
	delete user.iCamera;
	TestDuplicateL();
	delete scheduler;
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TRAPD(r, TestCameraL());
	Tap::Equal(r, KErrNone, "no call leaves");
	delete cleanup;
	return Tap::Finish();
}
