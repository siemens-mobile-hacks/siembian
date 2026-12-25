#include "ecam.h"
#include "fbsclient.h"
#include "tap.h"

const TInt KFrames = 5;
const TInt KWidth = 320;
const TInt KHeight = 240;

class TViewFinderUser : public MCameraObserver {
public:
	TViewFinderUser() : iCamera(NULL), iResult(KErrNone), iFrames(0), iWrongFrames(0) {
	}
	void ReserveComplete(TInt aError) {
		Finish(aError);
	}
	void PowerOnComplete(TInt aError) {
		Finish(aError);
	}
	void ViewFinderFrameReady(CFbsBitmap& aBitmap);
	void ImageReady(CFbsBitmap*, HBufC8* aData, TInt) {
		delete aData;
		Finish(KErrCorrupt);
	}
	void FrameBufferReady(MFrameBuffer*, TInt) {
		Finish(KErrCorrupt);
	}
	TInt Wait() {
		CActiveScheduler::Start();
		return iResult;
	}

	CCamera* iCamera;
	TInt iResult;
	TInt iFrames;
	TInt iWrongFrames;

private:
	void Finish(TInt aResult) {
		iResult = aResult;
		CActiveScheduler::Stop();
	}
};

void TViewFinderUser::ViewFinderFrameReady(CFbsBitmap& aBitmap) {
	if (aBitmap.SizeInPixels() != TSize(KWidth, KHeight)) {
		iCamera->StopViewFinder();
		return Finish(KErrCorrupt);
	}
	aBitmap.LockHeap(ETrue);
	const TUint16* row = reinterpret_cast<const TUint16*>(aBitmap.DataAddress()) + KWidth * KHeight / 2;
	TUint left = row[KWidth / 4];
	TUint right = row[KWidth * 3 / 4];
	aBitmap.UnlockHeap(ETrue);
	// The runner shows the camera a picture with a red left half and a blue right half.
	TBool red = (left >> 11) > 16 && (left & 0x1F) < 12;
	TBool blue = (right >> 11) < 12 && (right & 0x1F) > 16;
	if (!red || !blue) {
		++iWrongFrames;
		Tap::Print("    # left %04x, right %04x\n", left, right);
	}
	if (++iFrames == KFrames) {
		iCamera->StopViewFinder();
		Finish(KErrNone);
	}
}

static void TestViewFinderL() {
	CActiveScheduler* scheduler = new(ELeave) CActiveScheduler;
	CActiveScheduler::Install(scheduler);
	TViewFinderUser user;
	user.iCamera = CCamera::NewL(user, 0);
	user.iCamera->Reserve();
	Tap::Equal(user.Wait(), KErrNone, "reserve the camera");
	user.iCamera->PowerOn();
	Tap::Equal(user.Wait(), KErrNone, "switch the camera on");
	TSize size(KWidth, KHeight);
	user.iCamera->StartViewFinderBitmapsL(size);
	Tap::Check(size == TSize(KWidth, KHeight), "the camera accepts the requested size");
	Tap::Equal(user.Wait(), KErrNone, "the frames arrive as bitmaps of this size");
	Tap::Equal(user.iWrongFrames, 0, "every frame shows the picture in its colours");
	delete user.iCamera;
	delete scheduler;
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TInt r = FbsStartup();
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "start the bitmap server");
	Tap::Equal(RFbsSession::Connect(), KErrNone, "connect to the bitmap server");
	TRAP(r, TestViewFinderL());
	Tap::Equal(r, KErrNone, "no call leaves");
	RFbsSession::Disconnect();
	delete cleanup;
	return Tap::Finish();
}
