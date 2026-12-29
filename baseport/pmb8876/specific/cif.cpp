#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <pmb8876_clock_client.h>
#include <camera_hardware.h>

const TUint32 KCifYuvInput = CIF_INPUT_CONFIG_SYNC_PCLK | CIF_INPUT_CONFIG_MODE_YUV | CIF_INPUT_CONFIG_UNK4 |
	CIF_INPUT_CONFIG_EN;
const TUint32 KCifClearAll = CIF_ICR_MBL | CIF_ICR_FRAME | CIF_ICR_ERR;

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

class DPmb8876Cif : public DCameraPort {
public:
	virtual TInt Open(TDfc& aFrame);
	virtual TInt Capture(const TCameraFrameSize& aFrame, const TCameraFrameSize& aSource);
	virtual TInt Result(TPtrC8& aFrame);
	virtual void Stop();
	virtual void Close();
private:
	static void FrameIsr(TAny* aSelf);
	TInt Allocate(TInt aSize);
	void Release();
private:
	RPmb8876Clock iClock;
	TDfc* iFrame;
	DPlatChunkHw* iMapping;
	volatile TCifRegisters* iRegs;
	DPlatChunkHw* iBuffer;
	TPhysAddr iPhysical;
	TInt iCapacity;
	TInt iBytes;
};

DCameraPort* DCameraPort::New() {
	return new DPmb8876Cif;
}

TInt DPmb8876Cif::Open(TDfc& aFrame) {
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
	iRegs->iErrorMask = CIF_ERRIRQSM_OVERRUN | CIF_ERRIRQSM_UNK2;
	iRegs->iInput = KCifYuvInput;
	r = Interrupt::Bind(VIC_CIF_FRAME_IRQ, FrameIsr, this);
	if (r < 0)
		return r;
	iFrame = &aFrame;
	return Interrupt::Enable(VIC_CIF_FRAME_IRQ);
}

void DPmb8876Cif::Release() {
	if (!iBuffer)
		return;
	iBuffer->Close(NULL);
	iBuffer = NULL;
	Epoc::FreePhysicalRam(iPhysical, iCapacity);
	iCapacity = 0;
}

TInt DPmb8876Cif::Allocate(TInt aSize) {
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

TInt DPmb8876Cif::Capture(const TCameraFrameSize& aFrame, const TCameraFrameSize& aSource) {
	if (iRegs->iStatus & CIF_STAT_BUSY)
		return KErrInUse;
	TInt pixels = aFrame.iWidth * aFrame.iHeight;
	iBytes = pixels * 3 / 2;
	TInt r = Allocate(Kern::RoundToPageSize(iBytes));
	if (r != KErrNone)
		return r;

	TInt height = aSource.iWidth * aFrame.iHeight / aFrame.iWidth;
	iRegs->iX = 0;
	iRegs->iYStart = (aSource.iHeight - height) / 2;
	iRegs->iWidth = aSource.iWidth;
	iRegs->iHeight = height;
	iRegs->iHScale = (TUint64(aFrame.iWidth) << 22) / aSource.iWidth;
	iRegs->iVScale = (TUint64(aFrame.iHeight) << 22) / height;
	iRegs->iWidth0 = aFrame.iWidth;
	iRegs->iWidth1 = aFrame.iWidth;
	iRegs->iY = iPhysical;
	iRegs->iCb = iPhysical + pixels;
	iRegs->iCr = iPhysical + pixels + pixels / 4;
	iRegs->iSize = iBytes;
	iRegs->iErrorClear = CIF_ERRIRQSC_INPUT_END | CIF_ERRIRQSC_OVERRUN | CIF_ERRIRQSC_UNK2;
	iRegs->iClear = KCifClearAll;
	iRegs->iMask = CIF_IMSC_FRAME;
	iRegs->iControl = CIF_CTRL_WIN_EN | CIF_CTRL_SCALE_EN | CIF_CTRL_FORMAT_PLANAR420 | CIF_CTRL_PLANES_THREE |
		CIF_CTRL_MODE_SINGLE;
	return KErrNone;
}

void DPmb8876Cif::FrameIsr(TAny* aSelf) {
	DPmb8876Cif& self = *static_cast<DPmb8876Cif*>(aSelf);
	self.iRegs->iMask = 0;
	self.iRegs->iClear = CIF_ICR_FRAME;
	self.iFrame->Add();
}

TInt DPmb8876Cif::Result(TPtrC8& aFrame) {
	if (iRegs->iErrorStatus & (CIF_ERRIRQSS_OVERRUN | CIF_ERRIRQSS_UNK2))
		return KErrCorrupt;
	aFrame.Set(reinterpret_cast<const TUint8*>(iBuffer->LinearAddress()), iBytes);
	return KErrNone;
}

void DPmb8876Cif::Stop() {
	if (!iRegs)
		return;
	iRegs->iMask = 0;
	iRegs->iControl = 0;
	iRegs->iInput = 0;
	if (iFrame) {
		Interrupt::Unbind(VIC_CIF_FRAME_IRQ);
		iFrame->Cancel();
		iFrame = NULL;
	}
	iRegs->iClc = MOD_CLC_DISR;
}

void DPmb8876Cif::Close() {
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
