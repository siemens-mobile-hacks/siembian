#include <e32svr.h>
#include <u32hal.h>
#include "ecam.h"
#include "camera.h"
#include "jpeg.h"

const TUid KReserveComplete = { 0x101f7d3b };
const TUid KPowerComplete = { 0x101f7d3c };
const TInt KImageFormats = CCamera::EFormatJpeg | CCamera::EFormatYUV420Planar;
const TInt KVideoFormat = CCamera::EFormatYUV420Planar;
const TInt KImageSizes = 3;
const TInt KVideoSizes = 3;

static TSize VideoSize(TInt aIndex) {
	if (aIndex == 0)
		return TSize(320, 240);
	if (aIndex == 1)
		return TSize(176, 144);
	if (aIndex == 2)
		return TSize(128, 96);
	return TSize(0, 0);
}

static void ScaleVideo(TDes8& aFrame, TSize aSize) {
	if (aSize.iWidth == 320)
		return;
	TUint8* output = const_cast<TUint8*>(aFrame.Ptr());
	const TUint8* source = output;
	for (TInt plane = 0; plane < 3; ++plane) {
		TInt width = plane ? aSize.iWidth / 2 : aSize.iWidth;
		TInt height = plane ? aSize.iHeight / 2 : aSize.iHeight;
		TInt stride = plane ? 160 : 320;
		TInt rows = plane ? 120 : 240;
		TInt crop = rows * width / height;
		for (TInt y = 0; y < height; ++y) {
			const TUint8* row = source + (y * rows / height) * stride + (stride - crop) / 2;
			TInt xStep = (crop << 16) / width;
			TInt offset = xStep / 2;
			for (TInt x = 0; x < width; ++x) {
				*output++ = row[offset >> 16];
				offset += xStep;
			}
		}
		source += stride * rows;
	}
	aFrame.SetLength(aSize.iWidth * aSize.iHeight * 3 / 2);
}

static TSize FrameSize(TCameraSize aSize) {
	if (aSize == ECameraSxga)
		return TSize(1280, 1024);
	if (aSize == ECameraVga)
		return TSize(640, 480);
	return TSize(320, 240);
}

EXPORT_C TECAMEvent::TECAMEvent(TUid aType, TInt aError) : iEventType(aType), iErrorCode(aError) {
}

EXPORT_C TECAMEvent::TECAMEvent() : iEventType(KNullUid), iErrorCode(KErrNone) {
}

static void Unsupported() __attribute__((noreturn));

static void Unsupported() {
	User::Leave(KErrNotSupported);
	__builtin_unreachable();
}

class TCameraFrame : public MCameraBuffer, public MFrameBuffer {
public:
	TInt NumFrames() {
		return iData || iBitmap ? 1 : 0;
	}
	TDesC8* DataL(TInt aIndex) {
		if (aIndex || !iData)
			Unsupported();
		return iData;
	}
	CFbsBitmap* FrameL(TInt aIndex) {
		if (aIndex || !iBitmap)
			Unsupported();
		return iBitmap;
	}
	CFbsBitmap& BitmapL(TInt aIndex) {
		return *FrameL(aIndex);
	}
	RChunk& ChunkL() {
		Unsupported();
	}
	TInt ChunkOffsetL(TInt) {
		Unsupported();
	}
	TInt FrameSize(TInt aIndex) {
		return !aIndex && iData ? iData->Length() : 0;
	}
	void Release();
	CCameraSession* iOwner;
	HBufC8* iData;
	CFbsBitmap* iBitmap;
	TBool iHeld;
};

class TBitmapServer {
public:
	void OpenL();
	void Close();
	CFbsBitmap* ConvertL(const TDesC8& aI420, TSize aSize);
	void Destroy(CFbsBitmap* aBitmap);
private:
	typedef void (*TBitmapFunction)(CFbsBitmap*);
	typedef void (*TBitmapLock)(CFbsBitmap*, TBool);
	typedef TInt (*TCreate)(CFbsBitmap*, const TSize&, TInt);
	typedef TUint16* (*TAddress)(CFbsBitmap*);
	RLibrary iFbs;
	TBitmapFunction iConstruct;
	TBitmapFunction iDestruct;
	TCreate iCreate;
	TBitmapLock iLock;
	TBitmapLock iUnlock;
	TAddress iAddress;
	typedef void (*TDisconnect)();
	TDisconnect iDisconnect;
};

void TBitmapServer::OpenL() {
	if (iFbs.Handle())
		return;
	User::LeaveIfError(iFbs.Load(_L("fbscli.dll")));
	typedef TInt (*TConnect)();
	TConnect connect = reinterpret_cast<TConnect>(iFbs.Lookup(41));
	iDisconnect = reinterpret_cast<TDisconnect>(iFbs.Lookup(36));
	iConstruct = reinterpret_cast<TBitmapFunction>(iFbs.Lookup(31));
	iDestruct = reinterpret_cast<TBitmapFunction>(iFbs.Lookup(34));
	iCreate = reinterpret_cast<TCreate>(iFbs.Lookup(26));
	iLock = reinterpret_cast<TBitmapLock>(iFbs.Lookup(133));
	iUnlock = reinterpret_cast<TBitmapLock>(iFbs.Lookup(107));
	iAddress = reinterpret_cast<TAddress>(iFbs.Lookup(108));
	if (!connect || !iDisconnect || !iConstruct || !iDestruct || !iCreate || !iLock || !iUnlock || !iAddress) {
		iFbs.Close();
		Unsupported();
	}
	TInt r = connect();
	if (r != KErrNone) {
		iFbs.Close();
		User::Leave(r);
	}
}

void TBitmapServer::Destroy(CFbsBitmap* aBitmap) {
	if (!aBitmap)
		return;
	iDestruct(aBitmap);
	User::Free(aBitmap);
}

void TBitmapServer::Close() {
	if (iFbs.Handle())
		iDisconnect();
	iFbs.Close();
}

static TInt Clamp(TInt aValue) {
	return Min(255, Max(0, aValue >> 8));
}

CFbsBitmap* TBitmapServer::ConvertL(const TDesC8& aI420, TSize aSize) {
	const TInt KColor64K = 7;
	CFbsBitmap* bitmap = static_cast<CFbsBitmap*>(User::AllocZL(6 * sizeof(TUint32)));
	iConstruct(bitmap);
	TInt r = iCreate(bitmap, aSize, KColor64K);
	if (r != KErrNone) {
		Destroy(bitmap);
		User::Leave(r);
	}
	iLock(bitmap, ETrue);
	TUint16* dst = iAddress(bitmap);
	TInt pixels = aSize.iWidth * aSize.iHeight;
	const TUint8* y = aI420.Ptr();
	const TUint8* cb = y + pixels;
	const TUint8* cr = cb + pixels / 4;
	for (TInt row = 0; row < aSize.iHeight; ++row) {
		for (TInt x = 0; x < aSize.iWidth; ++x) {
			TInt index = row / 2 * (aSize.iWidth / 2) + x / 2;
			TInt u = cb[index] - 128;
			TInt v = cr[index] - 128;
			TInt l = 256 * *y++ + 128;
			TInt red = Clamp(l + 359 * v);
			TInt green = Clamp(l - 88 * u - 183 * v);
			TInt blue = Clamp(l + 454 * u);
			*dst++ = ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3);
		}
	}
	iUnlock(bitmap, ETrue);
	return bitmap;
}

class CCameraSession : public CActive {
public:
	enum TOperation {
		EIdle,
		EResume,
		EDiscard,
		EReserve,
		EPower,
		EPreview,
		EImage,
		EVideo
	};
	CCameraSession(MCameraObserver* aOld, MCameraObserver2* aNew);
	~CCameraSession();
	void RunL();
	void DoCancel();
	void Complete(TOperation aOp, TInt aResult);
	void PowerOn();
	void PowerOff();
	void StartPreviewL(TBool aBitmaps, TSize& aSize);
	void StartL(TOperation aOp, TCameraSize aSize);
	void Continue();
	void DeliverL(TOperation aOp);
	void ClearFrame();

	MCameraObserver* iOld;
	MCameraObserver2* iNew;
	RSgCamera iCamera;
	TOperation iOperation;
	TBool iPowered;
	TBool iPreview;
	TBool iVideo;
	TBool iVideoPrepared;
	TInt iVideoSize;
	TBool iImagePending;
	TBool iBitmaps;
	TCameraSize iSize;
	CCamera::TFormat iImageFormat;
	TInt iQuality;
	TCameraFrame iFrames[2];
	TCameraFrame* iFrame;
	TInt iBuffers;
	TPtr8 iOutput;
	TBitmapServer iServer;
	TUint32 iStarted;
	TInt iTickPeriod;
	TInt iIndex;
};

CCameraSession::CCameraSession(MCameraObserver* aOld, MCameraObserver2* aNew)
	: CActive(EPriorityStandard), iOld(aOld), iNew(aNew), iQuality(85), iOutput(NULL, 0) {
	iFrames[0].iOwner = iFrames[1].iOwner = this;
	iFrame = &iFrames[0];
	CActiveScheduler::Add(this);
}

CCameraSession::~CCameraSession() {
	PowerOff();
	iCamera.Close();
	iServer.Close();
}

void CCameraSession::ClearFrame() {
	delete iFrame->iData;
	iFrame->iData = NULL;
	iServer.Destroy(iFrame->iBitmap);
	iFrame->iBitmap = NULL;
	iFrame->iHeld = EFalse;
}

void CCameraSession::PowerOff() {
	iPreview = EFalse;
	iVideo = EFalse;
	iImagePending = EFalse;
	Cancel();
	if (iPowered)
		iCamera.PowerOff();
	iPowered = EFalse;
	iOperation = EIdle;
	iFrame = &iFrames[1];
	ClearFrame();
	iFrame = &iFrames[0];
	ClearFrame();
}

void CCameraSession::DoCancel() {
	if (iOperation != EReserve && iOperation != EResume && iCamera.Handle())
		iCamera.Cancel();
}

void CCameraSession::Complete(TOperation aOp, TInt aResult) {
	iOperation = aOp;
	TRequestStatus* status = &iStatus;
	iStatus = KRequestPending;
	SetActive();
	User::RequestComplete(status, aResult);
}

void CCameraSession::PowerOn() {
	if (IsActive())
		return;
	if (!iCamera.Handle() || iPowered) {
		Complete(EPower, iPowered ? KErrNone : KErrNotReady);
		return;
	}
	iOperation = EPower;
	iCamera.PowerOn(iStatus);
	SetActive();
}

void CCameraSession::StartPreviewL(TBool aBitmaps, TSize& aSize) {
	if (iPreview)
		User::Leave(KErrInUse);
	if (aBitmaps)
		iServer.OpenL();
	if (iOperation != EDiscard && iOperation != EResume)
		StartL(EPreview, ECameraQvga);
	iBitmaps = aBitmaps;
	iPreview = ETrue;
	aSize = FrameSize(ECameraQvga);
}

void CCameraSession::StartL(TOperation aOp, TCameraSize aSize) {
	if (!iPowered)
		User::Leave(KErrNotReady);
	if (IsActive() || iFrame->iHeld)
		User::Leave(KErrInUse);
	TSize size = FrameSize(aSize);
	TInt bytes = size.iWidth * size.iHeight * 3 / 2;
	if (!iFrame->iData || iFrame->iData->Des().MaxLength() < bytes) {
		ClearFrame();
		iFrame->iData = HBufC8::NewL(bytes);
	}
	iOutput.Set(iFrame->iData->Des());
	iOperation = aOp;
	iCamera.Capture(iStatus, aSize, iOutput);
	SetActive();
}

void CCameraSession::Continue() {
	if (IsActive() || !iPowered)
		return;
	if (iFrame->iHeld && iVideo && iBuffers == 2)
		iFrame = iFrame == &iFrames[0] ? &iFrames[1] : &iFrames[0];
	if (iFrame->iHeld)
		return;
	TOperation op = iImagePending ? EImage : iVideo ? EVideo : iPreview ? EPreview : EIdle;
	if (op == EIdle)
		return;
	TRAPD(r, StartL(op, op == EImage ? iSize : ECameraQvga));
	if (r != KErrNone)
		Complete(op, r);
}

void TCameraFrame::Release() {
	iHeld = EFalse;
	iOwner->Continue();
}

void CCameraSession::DeliverL(TOperation aOp) {
	if (aOp == EVideo) {
		TPtr8 frame = iFrame->iData->Des();
		ScaleVideo(frame, VideoSize(iVideoSize));
	}
	if (aOp == EImage && iImageFormat == CCamera::EFormatJpeg) {
		HBufC8* data = EncodeJpegL(*iFrame->iData, FrameSize(iSize), iQuality);
		delete iFrame->iData;
		iFrame->iData = data;
	}
	if (aOp == EPreview && iBitmaps) {
		iFrame->iBitmap = iServer.ConvertL(*iFrame->iData, FrameSize(ECameraQvga));
		delete iFrame->iData;
		iFrame->iData = NULL;
	}
}

void CCameraSession::RunL() {
	TOperation op = iOperation;
	iOperation = EIdle;
	if (op == EResume || op == EDiscard) {
		Continue();
		return;
	}
	TInt r = iStatus.Int();
	if (op == EReserve || op == EPower) {
		if (op == EPower && r == KErrNone)
			iPowered = ETrue;
		if (iNew) {
			iNew->HandleEvent(TECAMEvent(op == EReserve ? KReserveComplete : KPowerComplete, r));
		} else if (op == EReserve) {
			iOld->ReserveComplete(r);
		} else {
			iOld->PowerOnComplete(r);
		}
		return;
	}
	if (r == KErrNone) {
		TRAP(r, DeliverL(op));
	}
	if (r != KErrNone) {
		ClearFrame();
		iPreview = EFalse;
		iVideo = EFalse;
	}
	if (op == EImage || r != KErrNone)
		iImagePending = EFalse;
	if (op == EVideo) {
		TInt64 ticks = User::NTickCount() - iStarted;
		TTimeIntervalMicroSeconds elapsed(ticks * iTickPeriod);
		iFrame->MFrameBuffer::iElapsedTime = elapsed;
		iFrame->MCameraBuffer::iElapsedTime = elapsed;
		iFrame->MFrameBuffer::iIndexOfFirstFrameInBuffer = iIndex;
		iFrame->MCameraBuffer::iIndexOfFirstFrameInBuffer = iIndex++;
	}
	if (iNew) {
		iFrame->iHeld = r == KErrNone;
		if (op == EImage) {
			iNew->ImageBufferReady(*iFrame, r);
		} else if (op == EVideo) {
			TCameraFrame* delivered = iFrame;
			Continue();
			iNew->VideoBufferReady(*delivered, r);
		} else {
			iNew->ViewFinderReady(*iFrame, r);
		}
	} else if (op == EImage) {
		HBufC8* data = iFrame->iData;
		iFrame->iData = NULL;
		Continue();
		iOld->ImageReady(NULL, data, r);
	} else if (op == EVideo) {
		iFrame->iHeld = r == KErrNone;
		TCameraFrame* delivered = iFrame;
		Continue();
		iOld->FrameBufferReady(r == KErrNone ? delivered : NULL, r);
	} else if (r == KErrNone) {
		Complete(EResume, KErrNone);
		iOld->ViewFinderFrameReady(*iFrame->iBitmap);
	}
}

EXPORT_C TInt CCamera::CamerasAvailable() {
	return 1;
}

CCamera* CCamera::CreateL(MCameraObserver* aOld, MCameraObserver2* aNew, TInt aIndex) {
	if (aIndex != 0)
		User::Leave(KErrNotFound);
	TInt r = User::LoadLogicalDevice(_L("sgcamera.ldd"));
	if (r != KErrAlreadyExists)
		User::LeaveIfError(r);
	CCamera* camera = new(ELeave) CCamera;
	CleanupStack::PushL(camera);
	camera->iSession = new(ELeave) CCameraSession(aOld, aNew);
	CleanupStack::Pop(camera);
	return camera;
}

EXPORT_C CCamera* CCamera::NewL(MCameraObserver& aObserver, TInt aIndex) {
	return CreateL(&aObserver, NULL, aIndex);
}

EXPORT_C CCamera* CCamera::NewL(MCameraObserver2& aObserver, TInt aIndex, TInt aPriority) {
	if (aPriority < -100 || aPriority > 100)
		User::Leave(KErrArgument);
	return CreateL(NULL, &aObserver, aIndex);
}

CCamera* CCamera::DuplicateL(MCameraObserver* aOld, MCameraObserver2* aNew, TInt aHandle) {
	if (aHandle <= 0)
		User::Leave(KErrNotFound);
	CCamera* camera = CreateL(aOld, aNew, 0);
	CleanupStack::PushL(camera);
	User::LeaveIfError(camera->iSession->iCamera.Open(aHandle));
	camera->iSession->iPowered = ETrue;
	CleanupStack::Pop(camera);
	return camera;
}

EXPORT_C CCamera* CCamera::NewDuplicateL(MCameraObserver& aObserver, TInt aHandle) {
	return DuplicateL(&aObserver, NULL, aHandle);
}

EXPORT_C CCamera* CCamera::NewDuplicateL(MCameraObserver2& aObserver, TInt aHandle) {
	return DuplicateL(NULL, &aObserver, aHandle);
}

CCamera::~CCamera() {
	delete iSession;
}

void CCamera::CameraInfo(TCameraInfo& aInfo) const {
	Mem::FillZ(&aInfo, sizeof(aInfo));
	aInfo.iHardwareVersion = TVersion(1, 0, 0);
	aInfo.iSoftwareVersion = TVersion(1, 0, 0);
	aInfo.iOptionsSupported = TCameraInfo::EViewFinderBitmapsSupported | TCameraInfo::EImageCaptureSupported |
		TCameraInfo::EVideoCaptureSupported;
	aInfo.iMinZoomFactor = aInfo.iMaxZoomFactor = aInfo.iMaxDigitalZoomFactor = 1;
	aInfo.iNumImageSizesSupported = KImageSizes;
	aInfo.iImageFormatsSupported = KImageFormats;
	aInfo.iNumVideoFrameSizesSupported = KVideoSizes;
	aInfo.iNumVideoFrameRatesSupported = 1;
	aInfo.iVideoFrameFormatsSupported = KVideoFormat;
	aInfo.iMaxFramesPerBufferSupported = 1;
	aInfo.iMaxBuffersSupported = 2;
}

void CCamera::Reserve() {
	if (iSession->IsActive())
		return;
	TInt r = iSession->iCamera.Handle() ? KErrNone : iSession->iCamera.Open();
	iSession->Complete(CCameraSession::EReserve, r);
}

void CCamera::Release() {
	iSession->PowerOff();
	iSession->iCamera.Close();
}

void CCamera::PowerOn() {
	iSession->PowerOn();
}

void CCamera::PowerOff() {
	iSession->PowerOff();
}

TInt CCamera::Handle() {
	return iSession->iCamera.Handle() ? iSession->iCamera.CameraHandle() : 0;
}

void CCamera::SetZoomFactorL(TInt aValue) {
	if (aValue != 0)
		Unsupported();
}

TInt CCamera::ZoomFactor() const {
	return 0;
}

void CCamera::SetDigitalZoomFactorL(TInt aValue) {
	if (aValue != 0)
		Unsupported();
}

TInt CCamera::DigitalZoomFactor() const {
	return 0;
}

void CCamera::SetContrastL(TInt aValue) {
	if (aValue != 0)
		Unsupported();
}

TInt CCamera::Contrast() const {
	return 0;
}

void CCamera::SetBrightnessL(TInt aValue) {
	if (aValue != 0)
		Unsupported();
}

TInt CCamera::Brightness() const {
	return 0;
}

void CCamera::SetFlashL(TFlash aValue) {
	if (aValue != EFlashNone)
		Unsupported();
}

CCamera::TFlash CCamera::Flash() const {
	return EFlashNone;
}

void CCamera::SetExposureL(TExposure aValue) {
	if (aValue != EExposureAuto)
		Unsupported();
}

CCamera::TExposure CCamera::Exposure() const {
	return EExposureAuto;
}

void CCamera::SetWhiteBalanceL(TWhiteBalance aValue) {
	if (aValue != EWBAuto)
		Unsupported();
}

CCamera::TWhiteBalance CCamera::WhiteBalance() const {
	return EWBAuto;
}

void CCamera::SetViewFinderMirrorL(TBool aValue) {
	if (aValue != EFalse)
		Unsupported();
}

TBool CCamera::ViewFinderMirror() const {
	return EFalse;
}

void CCamera::StartViewFinderDirectL(RWsSession&, CWsScreenDevice&, RWindowBase&, TRect&) {
	Unsupported();
}

void CCamera::StartViewFinderDirectL(RWsSession&, CWsScreenDevice&, RWindowBase&, TRect&, TRect&) {
	Unsupported();
}

void CCamera::StartViewFinderBitmapsL(TSize& aSize) {
	iSession->StartPreviewL(ETrue, aSize);
}

void CCamera::StartViewFinderBitmapsL(TSize&, TRect&) {
	Unsupported();
}

void CCamera::StartViewFinderL(TFormat aFormat, TSize& aSize) {
	if (!iSession->iNew || aFormat != EFormatYUV420Planar)
		Unsupported();
	iSession->StartPreviewL(EFalse, aSize);
}

void CCamera::StartViewFinderL(TFormat, TSize&, TRect&) {
	Unsupported();
}

void CCamera::StopViewFinder() {
	iSession->iPreview = EFalse;
	if (iSession->iOperation == CCameraSession::EPreview)
		iSession->iOperation = CCameraSession::EDiscard;
}

TBool CCamera::ViewFinderActive() const {
	return iSession->iPreview;
}

void CCamera::PrepareImageCaptureL(TFormat aFormat, TInt aIndex) {
	if (aFormat != EFormatJpeg && aFormat != EFormatYUV420Planar)
		Unsupported();
	if (aIndex < 0 || aIndex >= KImageSizes)
		User::Leave(KErrArgument);
	if (iSession->iImagePending || iSession->iVideo)
		User::Leave(KErrInUse);
	iSession->iSize = static_cast<TCameraSize>(ECameraSxga - aIndex);
	iSession->iImageFormat = aFormat;
}

void CCamera::PrepareImageCaptureL(TFormat, TInt, const TRect&) {
	Unsupported();
}

void CCamera::CaptureImage() {
	if (iSession->iImagePending || iSession->iVideo)
		return;
	if (iSession->IsActive() && (!iSession->iPowered || !iSession->iImageFormat))
		return;
	iSession->iImagePending = ETrue;
	if (!iSession->iPowered || !iSession->iImageFormat) {
		iSession->Complete(CCameraSession::EImage, KErrNotReady);
		return;
	}
	iSession->Continue();
}

void CCamera::CancelCaptureImage() {
	iSession->iImagePending = EFalse;
	if (iSession->iOperation == CCameraSession::EImage)
		iSession->iOperation = CCameraSession::EDiscard;
}

void CCamera::EnumerateCaptureSizes(TSize& aSize, TInt aIndex, TFormat aFormat) const {
	aSize = TSize(0, 0);
	if (aIndex >= 0 && aIndex < KImageSizes && (aFormat == EFormatJpeg || aFormat == EFormatYUV420Planar))
		aSize = FrameSize(static_cast<TCameraSize>(ECameraSxga - aIndex));
}

void CCamera::PrepareVideoCaptureL(TFormat aFormat, TInt aSize, TInt aRate, TInt aBuffers, TInt aFrames) {
	if (aFormat != KVideoFormat || aSize < 0 || aSize >= KVideoSizes || aRate)
		Unsupported();
	if (aBuffers < 1 || aBuffers > 2 || aFrames != 1)
		Unsupported();
	if (iSession->iImagePending || iSession->iVideo)
		User::Leave(KErrInUse);
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &iSession->iTickPeriod, NULL));
	iSession->iBuffers = aBuffers;
	iSession->iVideoSize = aSize;
	iSession->iVideoPrepared = ETrue;
}

void CCamera::PrepareVideoCaptureL(TFormat, TInt, TInt, TInt, TInt, const TRect&) {
	Unsupported();
}

void CCamera::StartVideoCapture() {
	if (iSession->iVideo || iSession->iImagePending)
		return;
	if (iSession->IsActive() && (!iSession->iPowered || !iSession->iVideoPrepared))
		return;
	iSession->iVideo = ETrue;
	if (!iSession->iVideoPrepared || !iSession->iPowered) {
		iSession->Complete(CCameraSession::EVideo, KErrNotReady);
		return;
	}
	iSession->iIndex = 0;
	iSession->iStarted = User::NTickCount();
	iSession->Continue();
}

void CCamera::StopVideoCapture() {
	iSession->iVideo = EFalse;
	if (iSession->iOperation == CCameraSession::EVideo)
		iSession->iOperation = CCameraSession::EDiscard;
}

TBool CCamera::VideoCaptureActive() const {
	return iSession->iVideo;
}

void CCamera::EnumerateVideoFrameSizes(TSize& aSize, TInt aIndex, TFormat aFormat) const {
	aSize = aFormat == KVideoFormat ? VideoSize(aIndex) : TSize(0, 0);
}

void CCamera::EnumerateVideoFrameRates(TReal32& aRate, TInt aIndex, TFormat aFormat,
	TInt aSize, TExposure aExposure) const {
	aRate = 0;
	if (!aIndex && aSize >= 0 && aSize < KVideoSizes && aFormat == KVideoFormat && aExposure == EExposureAuto)
		aRate = FrameRate();
}

void CCamera::GetFrameSize(TSize& aSize) const {
	aSize = VideoSize(iSession->iVideoSize);
}

TReal32 CCamera::FrameRate() const {
	return 15.0f;
}

TInt CCamera::BuffersInUse() const {
	return iSession->iBuffers;
}

TInt CCamera::FramesPerBuffer() const {
	return iSession->iVideoPrepared;
}

void CCamera::SetJpegQuality(TInt aQuality) {
	iSession->iQuality = Min(100, Max(1, aQuality));
}

TInt CCamera::JpegQuality() const {
	return iSession->iQuality;
}

TAny* CCamera::CustomInterface(TUid) {
	return NULL;
}
