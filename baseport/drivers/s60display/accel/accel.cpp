#include <e32base.h>
#include <e32svr.h>
#include <u32hal.h>
#include <drivers/display_frame.h>

class RHardwareBitmap {
public:
	IMPORT_C TInt SetAsScreenReference(TInt aScreen);
	TInt iHandle;
};

enum TBitmapDisplayMode {
	EGray256 = 4,
	EColor64K = 7
};

enum TBitGdiExport {
	EBitmapLock = 63,
	EBitmapUnlock = 65,
	EBitmapGetInfo = 198
};

const TInt KFbsBitmapHeader = 131;
const TInt KFbsBitmap = 1;
const TInt KMinFillRows = 8;

enum TGraphicsFunction {
	EFilledRect = 0,
	EBitBlt = 5,
	EBitBltAlphaBitmap = 9
};

struct TGraphicsAcceleratorCaps {
	TInt iStructureSize;
	TInt iVersion;
	TUid iVendorUid;
	TUint iDisplayModes;
	TUint iClipping;
	TUint iMaskType;
	TUint iTransparency;
	TUint iAlphaChannel;
	TUint iAlphaBitmap;
	TUint iPatternSizes;
	TUint iPattern;
	TUint iPolygon;
	TUint iReserved[4];
};

__ASSERT_COMPILE(sizeof(TGraphicsAcceleratorCaps) == 64);

static const TGraphicsAcceleratorCaps KCapabilities = {
	sizeof(TGraphicsAcceleratorCaps), 1, {0}, 1 << EColor64K, 0, 0, 0, 0, 1, 0, 0, 0, {1, 0, 0, 0}
};

struct TGraphicsOperation {
	TInt iFunction;
	TInt iSize;
};

struct TFillRect : TGraphicsOperation {
	TRect iRect;
	TUint32 iColor;
};

struct TBitmapSpec {
	TUint8 iType;
	TUint8 iLock;
	TUint16 iSpare;
	TInt iHandle;
};

struct TBitBlt : TGraphicsOperation {
	TPoint iDest;
	TBitmapSpec iSource;
	TRect iRect;
};

struct TAlphaBlt : TBitBlt {
	TBitmapSpec iMask;
};

struct TBitmapInfo {
	TInt iMode;
	TUint8* iAddress;
	TSize iSize;
	TInt iStride;
	TInt iShift;
	TUint32 iPhysical;
};

struct TBitmapHeader {
	TInt iBytes;
	TInt iHeaderBytes;
	TSize iPixels;
	TSize iTwips;
	TInt iBitsPerPixel;
	TInt iColor;
	TInt iPaletteEntries;
	TInt iCompression;
};

__ASSERT_COMPILE(sizeof(TBitmapHeader) == 40);
__ASSERT_COMPILE(sizeof(TFillRect) == 28);
__ASSERT_COMPILE(sizeof(TBitBlt) == 40);
__ASSERT_COMPILE(sizeof(TAlphaBlt) == 48);

typedef TBitmapHeader (*TGetHeader)(TInt);
typedef void (*TBitmapLock)(const TBitmapSpec*, TInt*);
typedef TInt (*TGetInfo)(const TBitmapSpec*, TBitmapInfo*);

class CHardwareGraphicsAccelerator : public CBase {
public:
	IMPORT_C static CHardwareGraphicsAccelerator* NewL(RHardwareBitmap aBitmap);
	~CHardwareGraphicsAccelerator();
	IMPORT_C static const TGraphicsAcceleratorCaps* GenericCapabilities();
	virtual const TGraphicsAcceleratorCaps* Capabilities();
	virtual TInt Operation(const TGraphicsOperation& aOp);
	virtual TInt Operation(const TGraphicsOperation&, TInt, TRect*) {
		return KErrNotSupported;
	}
	virtual TInt Operation(TDes8&) {
		return KErrNotSupported;
	}
	virtual TInt Operation(TDes8&, TInt, TRect*) {
		return KErrNotSupported;
	}
private:
	virtual void Reserved_1() {}
	virtual void Reserved_2() {}
	virtual void Reserved_3() {}
	virtual void Reserved_4() {}
	void ConstructL();
	TInt Blit(const TBitBlt& aOp, const TBitmapSpec* aMask);
	TInt Draw(const TBitBlt& aOp, const TBitmapInfo& aSource, const TBitmapInfo* aMask);
private:
	RLibrary iBitGdi;
	RLibrary iFbs;
	TGetHeader iHeader;
	TBitmapLock iLock;
	TBitmapLock iUnlock;
	TGetInfo iGetInfo;
	TUint16* iPixels;
	TSize iSize;
};

EXPORT_C TInt RHardwareBitmap::SetAsScreenReference(TInt aScreen) {
	iHandle = aScreen;
	return aScreen == -1 ? KErrNone : KErrNotSupported;
}

EXPORT_C CHardwareGraphicsAccelerator* CHardwareGraphicsAccelerator::NewL(RHardwareBitmap aBitmap) {
	if (aBitmap.iHandle != -1)
		User::Leave(KErrNotSupported);
	CHardwareGraphicsAccelerator* self = new(ELeave) CHardwareGraphicsAccelerator;
	CleanupStack::PushL(self);
	self->ConstructL();
	CleanupStack::Pop(self);
	return self;
}

void CHardwareGraphicsAccelerator::ConstructL() {
	TVideoInfoV01Buf info;
	User::LeaveIfError(UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalCurrentModeInfo, &info, NULL));
	iSize = info().iSizeInPixels;
	if (info().iBitsPerPixel != 16 || info().iOffsetBetweenLines != iSize.iWidth * 2)
		User::Leave(KErrNotSupported);
	iPixels = reinterpret_cast<TUint16*>(info().iVideoAddress + info().iOffsetToFirstPixel);
	_LIT(KLibrary, "bitgdi.dll");
	User::LeaveIfError(iBitGdi.Load(KLibrary));
	iLock = reinterpret_cast<TBitmapLock>(iBitGdi.Lookup(EBitmapLock));
	iUnlock = reinterpret_cast<TBitmapLock>(iBitGdi.Lookup(EBitmapUnlock));
	iGetInfo = reinterpret_cast<TGetInfo>(iBitGdi.Lookup(EBitmapGetInfo));
	_LIT(KFbs, "fbscli.dll");
	User::LeaveIfError(iFbs.Load(KFbs));
	iHeader = reinterpret_cast<TGetHeader>(iFbs.Lookup(KFbsBitmapHeader));
	if (!iHeader || !iLock || !iUnlock || !iGetInfo)
		User::Leave(KErrNotSupported);
}

CHardwareGraphicsAccelerator::~CHardwareGraphicsAccelerator() {
	iFbs.Close();
	iBitGdi.Close();
}

EXPORT_C const TGraphicsAcceleratorCaps* CHardwareGraphicsAccelerator::GenericCapabilities() {
	return &KCapabilities;
}

const TGraphicsAcceleratorCaps* CHardwareGraphicsAccelerator::Capabilities() {
	return &KCapabilities;
}

static void DirtyRows(TInt aFirst, TInt aEnd) {
	UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRows, reinterpret_cast<TAny*>(aFirst),
		reinterpret_cast<TAny*>(aEnd));
}

TInt CHardwareGraphicsAccelerator::Operation(const TGraphicsOperation& aOp) {
	if (aOp.iFunction == EFilledRect && aOp.iSize == sizeof(TFillRect)) {
		const TFillRect& op = static_cast<const TFillRect&>(aOp);
		if (op.iRect.iTl.iX != 0 || op.iRect.iBr.iX != iSize.iWidth || op.iRect.Height() < KMinFillRows)
			return KErrNotSupported;
		TUint32 rgb = op.iColor;
		TDisplayFill fill;
		fill.iFirst = op.iRect.iTl.iY;
		fill.iEnd = op.iRect.iBr.iY;
		fill.iPixel = ((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x7E0) | ((rgb >> 3) & 31);
		TInt r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalFillRows, &fill, NULL);
		if (r != KErrNone)
			return KErrNotSupported;
		DirtyRows(fill.iFirst, fill.iEnd);
		return KErrNone;
	}
	if (aOp.iFunction == EBitBlt && aOp.iSize == sizeof(TBitBlt))
		return Blit(static_cast<const TBitBlt&>(aOp), NULL);
	if (aOp.iFunction == EBitBltAlphaBitmap && aOp.iSize == sizeof(TAlphaBlt)) {
		const TAlphaBlt& op = static_cast<const TAlphaBlt&>(aOp);
		return Blit(op, &op.iMask);
	}
	return KErrNotSupported;
}

TInt CHardwareGraphicsAccelerator::Blit(const TBitBlt& aOp, const TBitmapSpec* aMask) {
	const TBitmapSpec& source = aOp.iSource;
	if (source.iType != KFbsBitmap || (aMask && aMask->iType != KFbsBitmap))
		return KErrNotSupported;
	TInt count = 0;
	if (source.iLock)
		iLock(&source, &count);
	if (aMask && aMask->iLock)
		iLock(aMask, &count);
	TBitmapInfo bitmap;
	TBitmapInfo mask;
	TInt r = KErrNotSupported;
	if (!iHeader(source.iHandle).iCompression && (!aMask || !iHeader(aMask->iHandle).iCompression) &&
		iGetInfo(&source, &bitmap) == KErrNone && (!aMask || iGetInfo(aMask, &mask) == KErrNone))
		r = Draw(aOp, bitmap, aMask ? &mask : NULL);
	if (aMask && aMask->iLock)
		iUnlock(aMask, &count);
	if (source.iLock)
		iUnlock(&source, &count);
	if (r == KErrNone)
		DirtyRows(aOp.iDest.iY, aOp.iDest.iY + aOp.iRect.Height());
	return r;
}

static inline TInt Blend(TInt aSrc, TInt aDst, TInt aAlpha, TInt aBits) {
	TInt shift = 8 - aBits;
	TInt src = (aSrc << shift) | (aSrc >> (aBits - shift));
	TInt dst = (aDst << shift) | (aDst >> (aBits - shift));
	return (dst + (((src - dst) * aAlpha) >> 16)) >> shift;
}

TInt CHardwareGraphicsAccelerator::Draw(const TBitBlt& aOp, const TBitmapInfo& aSource, const TBitmapInfo* aMask) {
	const TRect& rect = aOp.iRect;
	if (aSource.iMode != EColor64K || aSource.iStride <= 0 || !aSource.iAddress)
		return KErrNotSupported;
	if (aMask && (aMask->iMode != EGray256 || aMask->iStride <= 0 || !aMask->iAddress || aMask->iSize != aSource.iSize))
		return KErrNotSupported;
	if (rect.iTl.iX < 0 || rect.iTl.iY < 0 || rect.iBr.iX > aSource.iSize.iWidth || rect.iBr.iY > aSource.iSize.iHeight)
		return KErrNotSupported;
	TInt width = rect.Width();
	TInt height = rect.Height();
	if (width <= 0 || height <= 0 || aOp.iDest.iX < 0 || aOp.iDest.iY < 0 ||
		aOp.iDest.iX > iSize.iWidth - width || aOp.iDest.iY > iSize.iHeight - height)
		return KErrNotSupported;
	TUint16* dst = iPixels + aOp.iDest.iY * iSize.iWidth + aOp.iDest.iX;
	for (TInt y = rect.iTl.iY; y < rect.iBr.iY; ++y) {
		const TUint16* src = reinterpret_cast<const TUint16*>(aSource.iAddress + y * aSource.iStride) + rect.iTl.iX;
		if (aMask) {
			const TUint8* mask = aMask->iAddress + y * aMask->iStride + rect.iTl.iX;
			for (TInt x = 0; x < width; ++x) {
				TInt alpha = mask[x] * 257;
				if (!alpha)
					continue;
				TInt s = src[x];
				TInt d = dst[x];
				TInt red = Blend(s >> 11, d >> 11, alpha, 5);
				TInt green = Blend((s >> 5) & 63, (d >> 5) & 63, alpha, 6);
				TInt blue = Blend(s & 31, d & 31, alpha, 5);
				dst[x] = (red << 11) | (green << 5) | blue;
			}
		} else {
			Mem::Copy(dst, src, width * 2);
		}
		dst += iSize.iWidth;
	}
	return KErrNone;
}
