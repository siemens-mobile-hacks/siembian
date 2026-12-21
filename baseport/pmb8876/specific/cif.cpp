#include <pmb8876_cif.h>
#include <pmb8876.h>

const TInt KCifFrameIrq = VIC_CIF_UNK1_IRQ;
const TUint32 KCifFrame = 1u << 1;
const TUint32 KCifBusy = 1u << 16;
const TUint32 KCifSingle = 1u << 1;
const TUint32 KCifScale = 1u << 4;
const TUint32 KCifPlanar420 = 4u << 5;
const TUint32 KCifWindow = 1u << 8;
const TUint32 KCifThreePlanes = 2u << 10;
const TUint32 KCifYuvInput = 0x511;
const TUint32 KCifErrors = 6;
const TUint32 KCifClearAll = 7;

struct TCifRegisters {
	TUint32 iClc;
	TUint32 iReserved04[7];
	TUint32 iControl;
	TUint32 iInput;
	TUint32 iStatus;
	TUint32 iY;
	TUint32 iCb;
	TUint32 iCr;
	TUint32 iSize;
	TUint32 iReserved3c[3];
	TUint32 iWidth0;
	TUint32 iReserved4c[9];
	TUint32 iHScale;
	TUint32 iVScale;
	TUint32 iPad;
	TUint32 iWidth1;
	TUint32 iX;
	TUint32 iYStart;
	TUint32 iWidth;
	TUint32 iHeight;
	TUint32 iErrorMask;
	TUint32 iErrorStatus;
	TUint32 iErrorClear;
	TUint32 iReserved9c;
	TUint32 iRaw;
	TUint32 iMask;
	TUint32 iMasked;
	TUint32 iClear;
};

__ASSERT_COMPILE(_FOFF(TCifRegisters, iClear) == 0xac);

TInt TPmb8876Cif::Open(TDfc& aFrame) {
	TInt r = iClock.Open(EClkCamif);
	if (r != KErrNone)
		return r;
	r = iClock.Enable();
	if (r != KErrNone)
		return r;
	r = DPlatChunkHw::New(iMapping, CIF_BASE, 4096, EMapAttrSupRw | EMapAttrFullyBlocking);
	if (r != KErrNone)
		return r;
	iRegs = reinterpret_cast<volatile TCifRegisters*>(iMapping->LinearAddress());
	iRegs->iClc = 1 << MOD_CLC_RMC_SHIFT;
	iRegs->iMask = 0;
	iRegs->iClear = KCifClearAll;
	iRegs->iErrorMask = KCifErrors;
	iRegs->iInput = KCifYuvInput;
	r = Interrupt::Bind(KCifFrameIrq, FrameIsr, this);
	if (r < 0)
		return r;
	iFrame = &aFrame;
	return Interrupt::Enable(KCifFrameIrq);
}

void TPmb8876Cif::Release() {
	if (!iBuffer)
		return;
	iBuffer->Close(NULL);
	iBuffer = NULL;
	Epoc::FreePhysicalRam(iPhysical, iCapacity);
	iCapacity = 0;
}

TInt TPmb8876Cif::Allocate(TInt aSize) {
	if (iCapacity == aSize)
		return KErrNone;
	NKern::ThreadEnterCS();
	Release();
	TInt r = Epoc::AllocPhysicalRam(aSize, iPhysical);
	if (r == KErrNone) {
		r = DPlatChunkHw::New(iBuffer, iPhysical, aSize, EMapAttrSupRw | EMapAttrFullyBlocking);
		if (r == KErrNone) {
			iCapacity = aSize;
		} else {
			Epoc::FreePhysicalRam(iPhysical, aSize);
		}
	}
	NKern::ThreadLeaveCS();
	return r;
}

TInt TPmb8876Cif::Capture(TInt aWidth, TInt aHeight, TInt aSourceWidth, TInt aSourceHeight) {
	if (iRegs->iStatus & KCifBusy)
		return KErrInUse;
	TInt pixels = aWidth * aHeight;
	iBytes = pixels * 3 / 2;
	TInt r = Allocate(Kern::RoundToPageSize(iBytes));
	if (r != KErrNone)
		return r;

	TInt height = aSourceWidth * aHeight / aWidth;
	iRegs->iX = 0;
	iRegs->iYStart = (aSourceHeight - height) / 2;
	iRegs->iWidth = aSourceWidth;
	iRegs->iHeight = height;
	iRegs->iHScale = (TUint64(aWidth) << 22) / aSourceWidth;
	iRegs->iVScale = (TUint64(aHeight) << 22) / height;
	iRegs->iWidth0 = aWidth;
	iRegs->iWidth1 = aWidth;
	iRegs->iY = iPhysical;
	iRegs->iCb = iPhysical + pixels;
	iRegs->iCr = iPhysical + pixels + pixels / 4;
	iRegs->iSize = iBytes;
	iRegs->iErrorClear = KCifClearAll;
	iRegs->iClear = KCifClearAll;
	iRegs->iMask = KCifFrame;
	iRegs->iControl = KCifWindow | KCifScale | KCifPlanar420 | KCifThreePlanes | KCifSingle;
	return KErrNone;
}

void TPmb8876Cif::FrameIsr(TAny* aSelf) {
	TPmb8876Cif& self = *static_cast<TPmb8876Cif*>(aSelf);
	self.iRegs->iMask = 0;
	self.iRegs->iClear = KCifFrame;
	self.iFrame->Add();
}

TInt TPmb8876Cif::Result(TPtrC8& aFrame) {
	if (iRegs->iErrorStatus & KCifErrors)
		return KErrCorrupt;
	aFrame.Set(reinterpret_cast<const TUint8*>(iBuffer->LinearAddress()), iBytes);
	return KErrNone;
}

void TPmb8876Cif::Stop() {
	if (!iRegs)
		return;
	iRegs->iMask = 0;
	iRegs->iControl = 0;
	iRegs->iInput = 0;
	if (iFrame) {
		Interrupt::Unbind(KCifFrameIrq);
		iFrame->Cancel();
		iFrame = NULL;
	}
	iRegs->iClc = MOD_CLC_DISR;
}

void TPmb8876Cif::Close() {
	NKern::ThreadEnterCS();
	Release();
	if (iMapping) {
		iMapping->Close(NULL);
		iMapping = NULL;
		iRegs = NULL;
	}
	NKern::ThreadLeaveCS();
	iClock.Close();
}
