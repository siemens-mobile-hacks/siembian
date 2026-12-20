#ifndef SG_ECAM_H
#define SG_ECAM_H

#include <e32base.h>

class CFbsBitmap;
class RWsSession;
class CWsScreenDevice;
class RWindowBase;
class CCameraSession;

struct TCameraInfo {
	enum TOptions {
		EViewFinderBitmapsSupported = 0x0002,
		EImageCaptureSupported = 0x0004,
		EVideoCaptureSupported = 0x0008
	};
	TVersion iHardwareVersion;
	TVersion iSoftwareVersion;
	TInt iOrientation;
	TUint32 iOptionsSupported;
	TUint32 iFlashModesSupported;
	TUint32 iExposureModesSupported;
	TUint32 iWhiteBalanceModesSupported;
	TInt iMinZoom;
	TInt iMaxZoom;
	TInt iMaxDigitalZoom;
	TReal32 iMinZoomFactor;
	TReal32 iMaxZoomFactor;
	TReal32 iMaxDigitalZoomFactor;
	TInt iNumImageSizesSupported;
	TUint32 iImageFormatsSupported;
	TInt iNumVideoFrameSizesSupported;
	TInt iNumVideoFrameRatesSupported;
	TUint32 iVideoFrameFormatsSupported;
	TInt iMaxFramesPerBufferSupported;
	TInt iMaxBuffersSupported;
};

__ASSERT_COMPILE(sizeof(TCameraInfo) == 80);

class TECAMEvent {
public:
	IMPORT_C TECAMEvent(TUid aType, TInt aError);
	IMPORT_C TECAMEvent();
	TUid iEventType;
	TInt iErrorCode;
};

class MFrameBuffer {
public:
	virtual TDesC8* DataL(TInt aIndex) = 0;
	virtual CFbsBitmap* FrameL(TInt aIndex) = 0;
	virtual void Release() = 0;
	TInt iIndexOfFirstFrameInBuffer;
	TTimeIntervalMicroSeconds iElapsedTime;
};

class MCameraBuffer {
public:
	virtual TInt NumFrames() = 0;
	virtual TDesC8* DataL(TInt aIndex) = 0;
	virtual CFbsBitmap& BitmapL(TInt aIndex) = 0;
	virtual RChunk& ChunkL() = 0;
	virtual TInt ChunkOffsetL(TInt aIndex) = 0;
	virtual TInt FrameSize(TInt aIndex) = 0;
	virtual void Release() = 0;
	TInt iIndexOfFirstFrameInBuffer;
	TTimeIntervalMicroSeconds iElapsedTime;
};

class MCameraObserver {
public:
	virtual void ReserveComplete(TInt aError) = 0;
	virtual void PowerOnComplete(TInt aError) = 0;
	virtual void ViewFinderFrameReady(CFbsBitmap& aFrame) = 0;
	virtual void ImageReady(CFbsBitmap* aBitmap, HBufC8* aData, TInt aError) = 0;
	virtual void FrameBufferReady(MFrameBuffer* aBuffer, TInt aError) = 0;
};

class MCameraObserver2 {
public:
	virtual void HandleEvent(const TECAMEvent& aEvent) = 0;
	virtual void ViewFinderReady(MCameraBuffer& aBuffer, TInt aError) = 0;
	virtual void ImageBufferReady(MCameraBuffer& aBuffer, TInt aError) = 0;
	virtual void VideoBufferReady(MCameraBuffer& aBuffer, TInt aError) = 0;
};

class CCamera : public CBase {
public:
	enum TFormat {
		EFormatJpeg = 0x10,
		EFormatFbsBitmapColor64K = 0x80,
		EFormatYUV420Planar = 0x800
	};
	enum TExposure { EExposureAuto };
	enum TFlash { EFlashNone };
	enum TWhiteBalance { EWBAuto };

	IMPORT_C static TInt CamerasAvailable();
	IMPORT_C static CCamera* NewL(MCameraObserver& aObserver, TInt aIndex);
	IMPORT_C static CCamera* NewL(MCameraObserver2& aObserver, TInt aIndex, TInt aPriority);
	IMPORT_C static CCamera* NewDuplicateL(MCameraObserver& aObserver, TInt aHandle);
	IMPORT_C static CCamera* NewDuplicateL(MCameraObserver2& aObserver, TInt aHandle);
	~CCamera();
	virtual void CameraInfo(TCameraInfo& aInfo) const;
	virtual void Reserve();
	virtual void Release();
	virtual void PowerOn();
	virtual void PowerOff();
	virtual TInt Handle();
	virtual void SetZoomFactorL(TInt aZoomFactor = 0);
	virtual TInt ZoomFactor() const;
	virtual void SetDigitalZoomFactorL(TInt aDigitalZoomFactor = 0);
	virtual TInt DigitalZoomFactor() const;
	virtual void SetContrastL(TInt aContrast);
	virtual TInt Contrast() const;
	virtual void SetBrightnessL(TInt aBrightness);
	virtual TInt Brightness() const;
	virtual void SetFlashL(TFlash aFlash = EFlashNone);
	virtual TFlash Flash() const;
	virtual void SetExposureL(TExposure aExposure = EExposureAuto);
	virtual TExposure Exposure() const;
	virtual void SetWhiteBalanceL(TWhiteBalance aWhiteBalance = EWBAuto);
	virtual TWhiteBalance WhiteBalance() const;
	virtual void StartViewFinderDirectL(RWsSession& aWs, CWsScreenDevice& aScreenDevice,
		RWindowBase& aWindow, TRect& aScreenRect);
	virtual void StartViewFinderDirectL(RWsSession& aWs, CWsScreenDevice& aScreenDevice,
		RWindowBase& aWindow, TRect& aScreenRect, TRect& aClipRect);
	virtual void StartViewFinderBitmapsL(TSize& aSize);
	virtual void StartViewFinderBitmapsL(TSize& aSize, TRect& aClipRect);
	virtual void StartViewFinderL(TFormat aImageFormat, TSize& aSize);
	virtual void StartViewFinderL(TFormat aImageFormat, TSize& aSize, TRect& aClipRect);
	virtual void StopViewFinder();
	virtual TBool ViewFinderActive() const;
	virtual void SetViewFinderMirrorL(TBool aMirror);
	virtual TBool ViewFinderMirror() const;
	virtual void PrepareImageCaptureL(TFormat aImageFormat, TInt aSizeIndex);
	virtual void PrepareImageCaptureL(TFormat aImageFormat, TInt aSizeIndex, const TRect& aClipRect);
	virtual void CaptureImage();
	virtual void CancelCaptureImage();
	virtual void EnumerateCaptureSizes(TSize& aSize, TInt aSizeIndex, TFormat aFormat) const;
	virtual void PrepareVideoCaptureL(TFormat aFormat, TInt aSizeIndex, TInt aRateIndex,
		TInt aBuffersToUse, TInt aFramesPerBuffer);
	virtual void PrepareVideoCaptureL(TFormat aFormat, TInt aSizeIndex, TInt aRateIndex,
		TInt aBuffersToUse, TInt aFramesPerBuffer, const TRect& aClipRect);
	virtual void StartVideoCapture();
	virtual void StopVideoCapture();
	virtual TBool VideoCaptureActive() const;
	virtual void EnumerateVideoFrameSizes(TSize& aSize, TInt aSizeIndex, TFormat aFormat) const;
	virtual void EnumerateVideoFrameRates(TReal32& aRate, TInt aRateIndex, TFormat aFormat,
		TInt aSizeIndex, TExposure aExposure = EExposureAuto) const;
	virtual void GetFrameSize(TSize& aSize) const;
	virtual TReal32 FrameRate() const;
	virtual TInt BuffersInUse() const;
	virtual TInt FramesPerBuffer() const;
	virtual void SetJpegQuality(TInt aQuality);
	virtual TInt JpegQuality() const;
	virtual TAny* CustomInterface(TUid aInterface);
private:
	static CCamera* CreateL(MCameraObserver* aObserver, MCameraObserver2* aObserver2, TInt aIndex);
	static CCamera* DuplicateL(MCameraObserver* aOld, MCameraObserver2* aNew, TInt aHandle);
	CCameraSession* iSession;
};

#endif
