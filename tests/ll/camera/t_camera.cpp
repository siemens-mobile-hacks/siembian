#include "camera.h"
#include "colorbars.h"
#include "tap.h"

struct TFormat {
	TCameraSize iSize;
	TInt iWidth;
	TInt iHeight;
	const char* iCaptured;
	const char* iColors;
	const char* iLines;
};

static const TFormat KFormats[] = {
	{ ECameraQvga, 320, 240, "capture QVGA", "QVGA shows the colour bars", "QVGA lines are in place" },
	{ ECameraVga, 640, 480, "capture VGA", "VGA shows the colour bars", "VGA lines are in place" },
	{ ECameraSxga, 1280, 1024, "capture SXGA", "SXGA shows the colour bars", "SXGA lines are in place" }
};
const TInt KFormatCount = sizeof(KFormats) / sizeof(KFormats[0]);

const TInt KReopenCount = 5;
const TInt KFrameUs = 500000;
const TInt KStackSize = 0x2000;
const TInt KDuringPowerUs = 0;
const TInt KDuringClockUs = 20000;
const TInt KDuringSensorSetupUs = 60000;
static const TInt KStartDelaysUs[] = { KDuringPowerUs, KDuringClockUs, KDuringSensorSetupUs };

static TInt FrameBytes(const TFormat& aFormat) {
	return aFormat.iWidth * aFormat.iHeight * 3 / 2;
}

static TBool HasBars(const TDesC8& aFrame, const TFormat& aFormat) {
	return ColorBars::AreShown(aFrame, TSize(aFormat.iWidth, aFormat.iHeight));
}

static TInt PowerOn(RSgCamera& aCamera) {
	TRequestStatus status;
	aCamera.PowerOn(status, ETrue);
	User::WaitForRequest(status);
	return status.Int();
}

static TInt Capture(RSgCamera& aCamera, TCameraSize aSize, TDes8& aFrame) {
	TRequestStatus status;
	aCamera.Capture(status, aSize, aFrame);
	User::WaitForRequest(status);
	return status.Int();
}

static void TestFormats(RSgCamera& aCamera, TDes8& aFrame) {
	for (TInt i = 0; i < KFormatCount; ++i) {
		const TFormat& format = KFormats[i];
		aFrame.Zero();
		Tap::Equal(Capture(aCamera, format.iSize, aFrame), KErrNone, format.iCaptured);
		Tap::Equal(aFrame.Length(), FrameBytes(format), "the frame has every plane");
		Tap::Check(HasBars(aFrame, format), format.iColors);
		Tap::Equal(ColorBars::CountShifted(aFrame, TSize(format.iWidth, format.iHeight)), 0, format.iLines);
	}
}

static void TestRequests(RSgCamera& aCamera, TDes8& aFrame) {
	TPtr8 small(const_cast<TUint8*>(aFrame.Ptr()), FrameBytes(KFormats[0]) - 1);
	Tap::Equal(Capture(aCamera, ECameraQvga, small), KErrOverflow, "a short buffer is refused");
	Tap::Equal(Capture(aCamera, TCameraSize(ECameraSxga + 1), aFrame), KErrArgument, "an unknown size is refused");
	Tap::Equal(PowerOn(aCamera), KErrAlreadyExists, "the camera is on already");

	TRequestStatus status;
	aFrame.Zero();
	aCamera.Capture(status, ECameraSxga, aFrame);
	aCamera.Cancel();
	User::WaitForRequest(status);
	Tap::Equal(status.Int(), KErrCancel, "cancel a capture");
	User::After(KFrameUs);
	Tap::Equal(aFrame.Length(), 0, "a cancelled capture does not write to the buffer");
	Tap::Equal(Capture(aCamera, ECameraSxga, aFrame), KErrNone, "capture after the cancelled one");
	Tap::Check(HasBars(aFrame, KFormats[ECameraSxga]), "the frame after the cancelled one is complete");
}

static void TestPeer(RSgCamera& aCamera, TDes8& aFrame, TDes8& aPeerFrame) {
	RSgCamera second;
	Tap::Equal(second.Open(), KErrInUse, "the camera has one owner");
	Tap::Equal(second.Open(aCamera.CameraHandle() ^ 2), KErrNotFound, "a wrong handle is refused");
	TInt r = second.Open(aCamera.CameraHandle());
	Tap::Equal(r, KErrNone, "a peer opens the camera by its handle");
	if (r != KErrNone)
		return;

	TRequestStatus ownerDone;
	TRequestStatus peerDone;
	aCamera.Capture(ownerDone, ECameraQvga, aFrame);
	second.Capture(peerDone, ECameraQvga, aPeerFrame);
	User::WaitForRequest(ownerDone);
	User::WaitForRequest(peerDone);
	Tap::Check(ownerDone == KErrNone && peerDone == KErrNone, "the owner and the peer capture together");
	Tap::Check(aFrame.Length() == FrameBytes(KFormats[0]) && aFrame == aPeerFrame, "both get the same frame");

	aCamera.Capture(ownerDone, ECameraSxga, aFrame);
	Tap::Equal(Capture(second, ECameraQvga, aPeerFrame), KErrInUse, "the peer cannot change the size of a capture");
	User::WaitForRequest(ownerDone);
	Tap::Equal(ownerDone.Int(), KErrNone, "the capture of the owner goes on");

	second.Capture(peerDone, ECameraSxga, aPeerFrame);
	aCamera.PowerOff();
	User::WaitForRequest(peerDone);
	Tap::Equal(peerDone.Int(), KErrCancel, "the power off cancels the capture of the peer");
	Tap::Equal(Capture(second, ECameraQvga, aPeerFrame), KErrNotReady, "the peer cannot use a camera that is off");
	second.Close();
}

static void TestCancelledStart(RSgCamera& aCamera) {
	TInt cancelled = 0;
	TInt started = 0;
	TInt delays = sizeof(KStartDelaysUs) / sizeof(KStartDelaysUs[0]);
	for (TInt i = 0; i < delays; ++i) {
		TRequestStatus status;
		aCamera.PowerOn(status, ETrue);
		User::AfterHighRes(KStartDelaysUs[i]);
		aCamera.Cancel();
		User::WaitForRequest(status);
		cancelled += status == KErrCancel;
		started += PowerOn(aCamera) == KErrNone;
		aCamera.PowerOff();
	}
	Tap::Equal(cancelled, delays, "cancel the start at every step");
	Tap::Equal(started, delays, "the camera starts after a cancelled start");
}

static TInt HoldCamera(TAny* aFrame) {
	RSgCamera camera;
	TInt r = camera.Open();
	if (r == KErrNone)
		r = PowerOn(camera);
	TRequestStatus status;
	if (r == KErrNone)
		camera.Capture(status, ECameraSxga, *static_cast<TDes8*>(aFrame));
	RThread::Rendezvous(r);
	User::WaitForAnyRequest();
	return KErrNone;
}

static void TestDeadClient(TDes8& aFrame) {
	RThread thread;
	TInt r = thread.Create(_L("camera client"), HoldCamera, KStackSize, NULL, &aFrame);
	Tap::Equal(r, KErrNone, "create another client");
	if (r != KErrNone)
		return;
	TRequestStatus ready;
	TRequestStatus dead;
	thread.Rendezvous(ready);
	thread.Logon(dead);
	thread.Resume();
	User::WaitForRequest(ready);
	Tap::Equal(ready.Int(), KErrNone, "the other client captures");
	thread.Kill(KErrNone);
	User::WaitForRequest(dead);
	thread.Close();
}

static void TestReopen(TDes8& aFrame) {
	TInt captured = 0;
	for (TInt i = 0; i < KReopenCount; ++i) {
		RSgCamera camera;
		TInt r = camera.Open();
		if (r == KErrNone)
			r = PowerOn(camera);
		if (r == KErrNone)
			r = Capture(camera, ECameraQvga, aFrame);
		if (r == KErrNone && HasBars(aFrame, KFormats[0]))
			++captured;
		camera.Close();
	}
	Tap::Equal(captured, KReopenCount, "open the camera and capture again and again");
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadLogicalDevice(_L("sgcamera"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the driver");
	RBuf8 frame;
	RBuf8 peerFrame;
	r = frame.Create(FrameBytes(KFormats[ECameraSxga]));
	if (r == KErrNone)
		r = peerFrame.Create(FrameBytes(KFormats[ECameraSxga]));
	Tap::Equal(r, KErrNone, "allocate the frames");
	if (r != KErrNone)
		return Tap::Finish();

	TestDeadClient(frame);
	TestReopen(frame);

	RSgCamera camera;
	r = camera.Open();
	Tap::Equal(r, KErrNone, "open the camera");
	if (r != KErrNone)
		return Tap::Finish();
	Tap::Equal(Capture(camera, ECameraQvga, frame), KErrNotReady, "a camera that is off cannot capture");
	RSgCamera early;
	Tap::Equal(early.Open(camera.CameraHandle()), KErrNotReady, "a peer waits for a camera that is on");
	TestCancelledStart(camera);
	Tap::Equal(PowerOn(camera), KErrNone, "power the camera on");
	TestFormats(camera, frame);
	TestRequests(camera, frame);
	TestPeer(camera, frame, peerFrame);
	camera.Close();
	return Tap::Finish();
}
