#include <e32base.h>
#include <e32debug.h>
#include "camera.h"

static void CheckFrameL(RSgCamera& aCamera, TCameraSize aSize, TInt aWidth, TInt aHeight) {
	TInt pixels = aWidth * aHeight;
	TInt bytes = pixels * 3 / 2;
	HBufC8* frame = HBufC8::NewLC(bytes);
	TPtr8 data = frame->Des();
	TRequestStatus status;
	aCamera.Capture(status, aSize, data);
	User::WaitForRequest(status);
	RDebug::Printf("Camera %dx%d result %d bytes %d", aWidth, aHeight, status.Int(), data.Length());
	User::LeaveIfError(status.Int());
	if (data.Length() != bytes)
		User::Leave(KErrCorrupt);

	static const TUint8 bars[3][8] = {
		{ 30, 47, 76, 92, 111, 140, 184, 231 },
		{ 136, 240, 78, 240, 16, 204, 16, 151 },
		{ 127, 114, 240, 240, 16, 16, 140, 129 }
	};
	TInt offset = 0;
	for (TInt plane = 0; plane < 3; ++plane) {
		TInt width = plane ? aWidth / 2 : aWidth;
		TInt height = plane ? aHeight / 2 : aHeight;
		for (TInt row = 0; row < height; ++row) {
			for (TInt bar = 0; bar < 8; ++bar) {
				TInt index = offset + row * width + (bar * 2 + 1) * width / 16;
				if (data[index] != bars[plane][bar]) {
					RDebug::Printf("Camera mismatch %d %d %d got %d", plane, row, bar, data[index]);
					User::Leave(KErrCorrupt);
				}
			}
		}
		offset += width * height;
	}
	CleanupStack::PopAndDestroy(frame);
}

static void CheckSharingL(RSgCamera& aCamera) {
	RSgCamera peer;
	if (peer.Open() != KErrInUse)
		User::Leave(KErrCorrupt);
	TInt handle = aCamera.CameraHandle();
	if (peer.Open(handle ^ 2) != KErrNotFound)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(peer.Open(handle));
	CleanupClosePushL(peer);
	HBufC8* first = HBufC8::NewLC(115200);
	HBufC8* second = HBufC8::NewLC(115200);
	TPtr8 left = first->Des();
	TPtr8 right = second->Des();
	TRequestStatus primary;
	TRequestStatus video;
	aCamera.Capture(primary, ECameraQvga, left);
	peer.Capture(video, ECameraQvga, right);
	User::WaitForRequest(primary);
	User::WaitForRequest(video);
	User::LeaveIfError(primary.Int());
	User::LeaveIfError(video.Int());
	if (left.Length() != 115200 || left != right)
		User::Leave(KErrCorrupt);
	peer.Capture(video, ECameraQvga, right);
	peer.Cancel();
	User::WaitForRequest(video);
	if (video != KErrCancel)
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(3, &peer);
}

static void TestL() {
	TInt r = User::LoadLogicalDevice(_L("sgcamera.ldd"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	RSgCamera camera;
	User::LeaveIfError(camera.Open());
	CleanupClosePushL(camera);
	TRequestStatus status;
	camera.PowerOn(status);
	camera.Cancel();
	User::WaitForRequest(status);
	if (status != KErrCancel)
		User::Leave(KErrCorrupt);
	camera.PowerOn(status, ETrue);
	User::WaitForRequest(status);
	RDebug::Printf("Camera power %d", status.Int());
	User::LeaveIfError(status.Int());
	TBuf8<4> small;
	camera.Capture(status, ECameraQvga, small);
	User::WaitForRequest(status);
	if (status != KErrOverflow)
		User::Leave(KErrCorrupt);
	CheckSharingL(camera);
	CheckFrameL(camera, ECameraQvga, 320, 240);
	CheckFrameL(camera, ECameraVga, 640, 480);
	CheckFrameL(camera, ECameraSxga, 1280, 1024);
	CheckFrameL(camera, ECameraQvga, 320, 240);
	CleanupStack::PopAndDestroy(&camera);
}

GLDEF_C TInt E32Main() {
	RDebug::Printf("Camera start");
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	RDebug::Printf("Camera result %d", r);
	return r;
}
