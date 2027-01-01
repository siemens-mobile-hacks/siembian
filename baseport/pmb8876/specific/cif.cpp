#include <kernel/kern_priv.h>
#include <pmb8876.h>
#include <pmb8876_clock_client.h>
#include <camera_hardware.h>

const TUint32 KCifYuvInput = CIF_INPUT_CONFIG_SYNC_PCLK | CIF_INPUT_CONFIG_MODE_YUV | CIF_INPUT_CONFIG_UNK4 |
	CIF_INPUT_CONFIG_EN;
const TUint32 KCifClearAll = CIF_ICR_MBL | CIF_ICR_FRAME | CIF_ICR_ERR;
const TInt KFrameEndMs = 500;

// The scaler does not work for larger frames. The Siemens firmware has the same limit (EL71 v45, 0xa0603b40).
const TInt KScalerMaxWidth = 352;
const TInt KScalerMaxHeight = 288;
const TInt KMaxWidth = 1280;
const TInt KMblPixels = 16;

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

struct TLinePair {
	TUint8 iY[KMaxWidth * 2];
	TUint8 iU[KMaxWidth / 2];
	TUint8 iV[KMaxWidth / 2];
};

class DPmb8876Cif : public DCameraPort {
public:
	virtual TInt Open(TDfc& aFrame);
	virtual TInt Capture(const TCameraFrameSize& aFrame, const TCameraFrameSize& aSource);
	virtual TInt Read(DThread* aClient, TAny* aOutput);
	virtual void Stop();
	virtual void Close();
private:
	static void FrameIsr(TAny* aSelf);
	TInt Allocate(TInt aSize);
	void Release();
	static void Unpack(const TUint8* aPair, TInt aWidth, TLinePair& aLines);
	TInt WriteMbl(DThread* aClient, TAny* aOutput, TLinePair& aLines);
private:
	RPmb8876Clock iClock;
	TDfc* iFrame;
	DPlatChunkHw* iMapping;
	volatile TCifRegisters* iRegs;
	DPlatChunkHw* iBuffer;
	TPhysAddr iPhysical;
	TInt iCapacity;
	TCameraFrameSize iOutput;
	TCameraFrameSize iStored;
	TBool iIsMbl;
};

static TInt FrameBytes(const TCameraFrameSize& aSize) {
	return aSize.iWidth * aSize.iHeight * 3 / 2;
}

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
	TCameraFrameSize window = { aSource.iWidth, aSource.iWidth * aFrame.iHeight / aFrame.iWidth };
	TBool isMbl = aFrame.iWidth > KScalerMaxWidth || aFrame.iHeight > KScalerMaxHeight;
	TBool isWhole = window.iWidth == aFrame.iWidth;
	TBool isHalved = window.iWidth == aFrame.iWidth * 2;
	if (isMbl && (window.iWidth > KMaxWidth || (!isWhole && !isHalved)))
		return KErrNotSupported;
	const TCameraFrameSize& stored = isMbl ? window : aFrame;
	TInt r = Allocate(Kern::RoundToPageSize(FrameBytes(stored)));
	if (r != KErrNone)
		return r;
	iOutput = aFrame;
	iStored = stored;
	iIsMbl = isMbl;

	iRegs->iX = 0;
	iRegs->iYStart = (aSource.iHeight - window.iHeight) / 2;
	iRegs->iWidth = window.iWidth;
	iRegs->iHeight = window.iHeight;
	iRegs->iWidth0 = iStored.iWidth;
	iRegs->iWidth1 = iStored.iWidth;
	iRegs->iY = iPhysical;
	iRegs->iSize = FrameBytes(iStored);
	iRegs->iErrorClear = CIF_ERRIRQSC_INPUT_END | CIF_ERRIRQSC_OVERRUN | CIF_ERRIRQSC_UNK2;
	iRegs->iClear = KCifClearAll;
	iRegs->iMask = CIF_IMSC_FRAME;
	TUint32 control = CIF_CTRL_WIN_EN | CIF_CTRL_MODE_SINGLE;
	if (isMbl) {
		control |= CIF_CTRL_FORMAT_MBL420 | CIF_CTRL_PLANES_ONE;
	} else {
		iRegs->iHScale = (TUint64(iStored.iWidth) << 22) / window.iWidth;
		iRegs->iVScale = (TUint64(iStored.iHeight) << 22) / window.iHeight;
		TInt pixels = iStored.iWidth * iStored.iHeight;
		iRegs->iCb = iPhysical + pixels;
		iRegs->iCr = iPhysical + pixels + pixels / 4;
		control |= CIF_CTRL_SCALE_EN | CIF_CTRL_FORMAT_PLANAR420 | CIF_CTRL_PLANES_THREE;
	}
	iRegs->iControl = control;
	return KErrNone;
}

void DPmb8876Cif::FrameIsr(TAny* aSelf) {
	DPmb8876Cif& self = *static_cast<DPmb8876Cif*>(aSelf);
	self.iRegs->iMask = 0;
	self.iRegs->iClear = CIF_ICR_FRAME;
	self.iFrame->Add();
}

static void AverageLines(TUint8* aOutput, const TUint8* aFirst, const TUint8* aSecond, TInt aWidth) {
	for (TInt x = 0; x < aWidth; x += 2)
		aOutput[x / 2] = (aFirst[x] + aFirst[x + 1] + aSecond[x] + aSecond[x + 1]) / 4;
}

static TInt Write(DThread* aClient, TAny* aOutput, const TUint8* aData, TInt aLength, TInt aOffset) {
	return Kern::ThreadDesWrite(aClient, aOutput, TPtrC8(aData, aLength), aOffset, KChunkShiftBy0, NULL);
}

// A pair of lines is the luma of the even line, then for every 16 pixels the luma of the odd line, 8 Cb and 8 Cr.
void DPmb8876Cif::Unpack(const TUint8* aPair, TInt aWidth, TLinePair& aLines) {
	memcpy(aLines.iY, aPair, aWidth);
	const TUint8* block = aPair + aWidth;
	for (TInt x = 0; x < aWidth; x += KMblPixels) {
		memcpy(&aLines.iY[aWidth + x], block, KMblPixels);
		memcpy(&aLines.iU[x / 2], block + KMblPixels, KMblPixels / 2);
		memcpy(&aLines.iV[x / 2], block + KMblPixels * 3 / 2, KMblPixels / 2);
		block += KMblPixels * 2;
	}
}

// The last write sets the length of the output, so it has to be the end of the last plane.
TInt DPmb8876Cif::WriteMbl(DThread* aClient, TAny* aOutput, TLinePair& aLines) {
	const TUint8* frame = reinterpret_cast<const TUint8*>(iBuffer->LinearAddress());
	TBool isHalved = iStored.iWidth != iOutput.iWidth;
	TInt width = iOutput.iWidth;
	TInt lumaBytes = width * iOutput.iHeight;
	TInt pairBytes = iStored.iWidth * 3;
	TInt pairLuma = isHalved ? width : width * 2;
	TInt r = KErrNone;
	for (TInt pair = 0; pair < iStored.iHeight / 2 && r == KErrNone; ++pair) {
		Unpack(frame + pair * pairBytes, iStored.iWidth, aLines);
		if (isHalved)
			AverageLines(aLines.iY, aLines.iY, &aLines.iY[iStored.iWidth], iStored.iWidth);
		r = Write(aClient, aOutput, aLines.iY, pairLuma, pair * pairLuma);
		if (isHalved && !(pair & 1))
			continue;

		if (isHalved) {
			AverageLines(aLines.iU, aLines.iU, aLines.iU, width);
			AverageLines(aLines.iV, aLines.iV, aLines.iV, width);
		}
		TInt chroma = lumaBytes + (isHalved ? pair / 2 : pair) * (width / 2);
		if (r == KErrNone)
			r = Write(aClient, aOutput, aLines.iU, width / 2, chroma);
		if (r == KErrNone)
			r = Write(aClient, aOutput, aLines.iV, width / 2, chroma + lumaBytes / 4);
	}
	return r;
}

TInt DPmb8876Cif::Read(DThread* aClient, TAny* aOutput) {
	if (iRegs->iErrorStatus & (CIF_ERRIRQSS_OVERRUN | CIF_ERRIRQSS_UNK2))
		return KErrCorrupt;
	if (!iIsMbl) {
		const TUint8* frame = reinterpret_cast<const TUint8*>(iBuffer->LinearAddress());
		return Write(aClient, aOutput, frame, FrameBytes(iStored), 0);
	}

	NKern::ThreadEnterCS();
	TLinePair* lines = new TLinePair;
	TInt r = lines ? WriteMbl(aClient, aOutput, *lines) : KErrNoMemory;
	delete lines;
	NKern::ThreadLeaveCS();
	return r;
}

void DPmb8876Cif::Stop() {
	if (!iRegs)
		return;
	iRegs->iMask = 0;
	iRegs->iControl &= ~CIF_CTRL_MODE;
	// Without its clock the port would keep the frame in progress and write the rest of it after the next start.
	for (TInt ms = 0; (iRegs->iStatus & CIF_STAT_BUSY) && ms < KFrameEndMs; ++ms)
		NKern::Sleep(NKern::TimerTicks(1));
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
