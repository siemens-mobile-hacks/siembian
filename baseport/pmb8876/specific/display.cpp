#include <videodriver.h>
#include <kernel/kernel.h>
#include <kernel/kern_priv.h>
#include <kernel/kpower.h>
#include <kernel/cache.h>
#include <assp.h>
#include <drivers/dma.h>
#include <pmb8876.h>
#include <pmb8876_dma.h>
#include <pmb8876_dif.h>
#include <pmb8876_display.h>
#include <pmic.h>
#include <pmb8876_cpuvote.h>
#include <display_frame.h>

const TInt KConfigLcdBitsPerPixel = 16;
const TInt KConfigLcdMaxDisplayColors = 65536;
const TInt KConfigLcdNumberOfDisplayModes = 1;
const TInt KConfigLcdDisplayMode = 0;

const TInt KConfigInitialDisplayContrast = 128;
const TInt KConfigLcdMinDisplayContrast = 1;
const TInt KConfigLcdMaxDisplayContrast = 255;
const TInt KConfigInitialDisplayBrightness = 128;
const TInt KConfigLcdMinDisplayBrightness = 1;
const TInt KConfigLcdMaxDisplayBrightness = 255;

const TInt KRefreshIntervalMs = 40;
const TInt KFrameTimeoutMs = 100;
const TInt KFrameCoalesceMs = 15;
const TUint KVideoMapping = EMapAttrUserRw | EMapAttrCachedWBRA;

enum TLcdMessage {
	ELcdOff,
	ELcdOn,
	ELcdDirectAccess,
	ELcdUpdate,
	ELcdFill,
	ELcdDirty
};

enum TRefreshMode {
	ENoDisplayClient,
	EPeriodicRefresh,
	EExplicitRefresh
};

const TInt KLcdDfcQPriority = 27;
const TInt KDmaDesCount = 16;
const TUint8 KDmaDfcPriority = 3;

_LIT(KLitLcd, "LCD");
_LIT8(KLitLcd8, "LCD");

NONSHARABLE_CLASS(DLcdPowerHandler) : public DPowerHandler {
public:
	DLcdPowerHandler();
	TInt Create();
	TInt HalFunction(TInt aFunction, TAny* a1, TAny* a2);
	void HandleMsg();
	void DisplayOn();
	void UpdateBacklight();
	void Refresh();
	void FillComplete(TInt aResult);
	void FrameSent(DDmaRequest::TResult aResult);
public:
	virtual void PowerDown(TPowerState);
	virtual void PowerUp();
	void PowerUpDfc();
	void PowerDownDfc();
private:
	void DisplayOff();
	void PowerUpLcd();
	void PowerDownLcd();
	void SendMessage(TLcdMessage aMessage, TInt aFirstRow = 0, TInt aEndRow = 0, TInt aLeft = 0, TInt aRight = 0);
	void ScreenInfo(TScreenInfoV01& aInfo);
	TInt SetContrast(TInt aContrast);
	TInt SetBrightness(TInt aBrightness);
	void SplashScreen();
	void UpdateRegion(TInt aFirstRow, TInt aEndRow, TInt aLeft, TInt aRight, TBool aDefer);
	void SendFrame();
	TInt StartFill(TThreadMessage& aMessage);
	void StopTransfer();
	void RetryFrame();
	TInt StartTransfer(const TDisplayDamage& aRegion);
private:
	MDisplayPanel* iPanel;
	TDifBus iBus;
	TCpuClockVote iCpuVote;
	TInt iDmaOffset;
	TInt iDmaBytes;
	TInt iDmaRowBytes;
	TDisplayDamage iPending;
	TRefreshMode iRefreshMode;
	TDynamicDfcQue* iDfcQ;
	TMessageQue iMsgQ;
	TDfc iPowerUpDfc;
	TDfc iPowerDownDfc;
	TDfc iDisplayOnDfc;
	TDfc iFrameDfc;
	TDfc iBacklightDfc;
	NTimer iFrameTimer;
	DPlatChunkHw* iChunk;
	TPhysAddr iVideoRamPhys;
	TVideoInfoV01 iVideoInfo;
	TDmaChannel* iDmaChannel;
	DDmaRequest* iDmaRequest;
	TDmaChannel* iFillChannel;
	DDmaRequest* iFillRequest;
	NTimer iFillTimer;
	TDfc iFillTimeout;
	TBool iDisplayOn;
	TBool iFrameInProgress;
	TBool iPanelOn;
	TBool iWsSwitchOnScreen;
	TBool iBacklightOn;
	TInt iContrast;
	TInt iBrightness;
	friend class DisplayFrame;
};

static DLcdPowerHandler* TheLcdPowerHandler;

static TInt halFunction(TAny* aPtr, TInt aFunction, TAny* a1, TAny* a2) {
	return static_cast<DLcdPowerHandler*>(aPtr)->HalFunction(aFunction, a1, a2);
}

static void rxMsg(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->HandleMsg();
}

static void powerUpDfc(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->PowerUpDfc();
}

static void powerDownDfc(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->PowerDownDfc();
}

static void displayOnDfc(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->DisplayOn();
}

static void frameDfc(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->Refresh();
}

static void backlightDfc(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->UpdateBacklight();
}

static void fillDone(DDmaRequest::TResult aResult, TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->FillComplete(aResult == DDmaRequest::EOk ? KErrNone : KErrGeneral);
}

static void fillTimeout(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->FillComplete(KErrTimedOut);
}

static void frameSent(DDmaRequest::TResult aResult, TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->FrameSent(aResult);
}

DLcdPowerHandler::DLcdPowerHandler()
	: DPowerHandler(KLitLcd),
	iMsgQ(rxMsg, this, NULL, 1),
	iPowerUpDfc(powerUpDfc, this, 6),
	iPowerDownDfc(powerDownDfc, this, 7),
	iDisplayOnDfc(displayOnDfc, this, 5),
	iFrameDfc(frameDfc, this, 4),
	iBacklightDfc(backlightDfc, this, 3),
	iFillTimeout(fillTimeout, this, 2),
	iBacklightOn(ETrue),
	iContrast(KConfigInitialDisplayContrast),
	iBrightness(KConfigInitialDisplayBrightness) {
}

TInt DLcdPowerHandler::Create() {
	iPanel = DisplayBoardPanel();
	if (iPanel == NULL)
		return KErrNotSupported;
	TInt r = iCpuVote.Create(KLitLcd8);
	if (r != KErrNone)
		return r;
	const TDisplayGeometry& geometry = iPanel->Geometry();
	TInt offsetBetweenLines = geometry.iWidth * KConfigLcdBitsPerPixel / 8;

	r = Kern::DynamicDfcQCreate(iDfcQ, KLcdDfcQPriority, KLitLcd);
	if (r != KErrNone)
		return r;

	TInt videoRamSize = Kern::RoundToPageSize(offsetBetweenLines * geometry.iHeight);
	NKern::ThreadEnterCS();
	r = Epoc::AllocPhysicalRam(videoRamSize, iVideoRamPhys);
	if (r == KErrNone)
		r = DPlatChunkHw::New(iChunk, iVideoRamPhys, videoRamSize, KVideoMapping);
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		return r;

	TDmaChannel::SCreateInfo dmaInfo;
	dmaInfo.iCookie = EDmaChannelDifTx;
	dmaInfo.iDesCount = KMaxDifDmaRows;
	dmaInfo.iDfcQ = iDfcQ;
	dmaInfo.iDfcPriority = KDmaDfcPriority;
	r = TDmaChannel::Open(dmaInfo, iDmaChannel);
	if (r != KErrNone)
		return r;
	iDmaRequest = new DDmaRequest(*iDmaChannel, frameSent, this);
	if (iDmaRequest == NULL)
		return KErrNoMemory;

	iVideoInfo.iSizeInPixels.iWidth = geometry.iWidth;
	iVideoInfo.iSizeInPixels.iHeight = geometry.iHeight;
	iVideoInfo.iSizeInTwips.iWidth = geometry.iWidthInTwips;
	iVideoInfo.iSizeInTwips.iHeight = geometry.iHeightInTwips;
	iVideoInfo.iIsMono = EFalse;
	iVideoInfo.iIsPalettized = EFalse;
	iVideoInfo.iBitsPerPixel = KConfigLcdBitsPerPixel;
	iVideoInfo.iVideoAddress = iChunk->LinearAddress();
	iVideoInfo.iOffsetToFirstPixel = 0;
	iVideoInfo.iOffsetBetweenLines = offsetBetweenLines;
	iVideoInfo.iIsPixelOrderRGB = ETrue;
	iVideoInfo.iIsPixelOrderLandscape = EFalse;
	iVideoInfo.iDisplayMode = KConfigLcdDisplayMode;
	SplashScreen();

	r = Kern::AddHalEntry(EHalGroupDisplay, halFunction, this);
	if (r != KErrNone)
		return r;

	iPowerUpDfc.SetDfcQ(iDfcQ);
	iPowerDownDfc.SetDfcQ(iDfcQ);
	iDisplayOnDfc.SetDfcQ(iDfcQ);
	iFrameDfc.SetDfcQ(iDfcQ);
	iFillTimeout.SetDfcQ(iDfcQ);
	iBacklightDfc.SetDfcQ(iDfcQ);
	iMsgQ.SetDfcQ(iDfcQ);
	iMsgQ.Receive();
	Add();
	iDisplayOnDfc.Enque();
	return KErrNone;
}

void DLcdPowerHandler::DisplayOn() {
	if (iDisplayOn)
		return;
	iDisplayOn = ETrue;
	PowerUpLcd();
}

void DLcdPowerHandler::DisplayOff() {
	if (!iDisplayOn)
		return;
	iDisplayOn = EFalse;
	PowerDownLcd();
}

void DLcdPowerHandler::PowerUpDfc() {
	DisplayOn();
	PowerUpDone();
}

void DLcdPowerHandler::PowerDownDfc() {
	DisplayOff();
	PowerDownDone();
}

void DLcdPowerHandler::PowerDown(TPowerState) {
	iPowerDownDfc.Enque();
}

void DLcdPowerHandler::PowerUp() {
	iPowerUpDfc.Enque();
}

void DLcdPowerHandler::PowerUpLcd() {
	iCpuVote.Request(ECpu104MHz);
	iBus.Configure(iPanel->BusTiming());
	iPanel->Initialise(iBus);
	Refresh();
}

void DLcdPowerHandler::PowerDownLcd() {
	iFrameTimer.Cancel();
	iFrameDfc.Cancel();
	if (iFrameInProgress)
		StopTransfer();
	iPending.iBottom = 0;
	iPanelOn = EFalse;
	UpdateBacklight();
	iPanel->SwitchOff(iBus);
	iCpuVote.Release();
}

void DLcdPowerHandler::StopTransfer() {
	iDmaChannel->CancelAll();
	iBus.EndFrameTransfer();
	iFrameInProgress = EFalse;
}

void DLcdPowerHandler::RetryFrame() {
	iPending.iLeft = 0;
	iPending.iRight = iVideoInfo.iSizeInPixels.iWidth;
	iPending.iTop = 0;
	iPending.iBottom = iVideoInfo.iSizeInPixels.iHeight;
	iFrameTimer.OneShot(NKern::TimerTicks(KRefreshIntervalMs), iFrameDfc);
}

void DLcdPowerHandler::Refresh() {
	if (iFrameInProgress) {
		Kern::Printf("LCD: DMA timeout");
		StopTransfer();
	} else if (iPending.iBottom) {
		SendFrame();
		return;
	}
	UpdateRegion(0, iVideoInfo.iSizeInPixels.iHeight, 0, iVideoInfo.iSizeInPixels.iWidth, EFalse);
}

void DLcdPowerHandler::UpdateRegion(TInt aFirstRow, TInt aEndRow, TInt aLeft, TInt aRight, TBool aDefer) {
	if (!iDisplayOn)
		return;
	TBool pending = iPending.iBottom != 0;
	if (!aRight)
		aRight = iVideoInfo.iSizeInPixels.iWidth;
	iPending.iLeft = pending ? Min(iPending.iLeft, aLeft) : aLeft;
	iPending.iRight = pending ? Max(iPending.iRight, aRight) : aRight;
	iPending.iTop = pending ? Min(iPending.iTop, aFirstRow) : aFirstRow;
	iPending.iBottom = Max(iPending.iBottom, aEndRow);
	if (iFrameInProgress)
		return;
	if (aDefer) {
		if (pending)
			return;
		iFrameTimer.Cancel();
		iFrameTimer.OneShot(NKern::TimerTicks(KFrameCoalesceMs), iFrameDfc);
	} else {
		SendFrame();
	}
}

void DLcdPowerHandler::SendFrame() {
	iFrameTimer.Cancel();
	iFrameDfc.Cancel();
	TInt r = StartTransfer(iPending);
	iPending.iBottom = 0;
	if (r != KErrNone) {
		Kern::Printf("LCD: DMA start failed %d", r);
		RetryFrame();
		return;
	}
	iFrameInProgress = ETrue;
	iFrameTimer.OneShot(NKern::TimerTicks(KFrameTimeoutMs), iFrameDfc);
	iBus.RequestFrameData();
}

TInt DLcdPowerHandler::StartTransfer(const TDisplayDamage& aRegion) {
	TInt stride = iVideoInfo.iOffsetBetweenLines;
	TInt height = aRegion.iBottom - aRegion.iTop;
	const TInt KPixelsPerBurst = 16;
	TInt left = aRegion.iLeft & ~(KPixelsPerBurst - 1);
	TInt right = (aRegion.iRight + KPixelsPerBurst - 1) & ~(KPixelsPerBurst - 1);
	if (height > KMaxDifDmaRows || right > iVideoInfo.iSizeInPixels.iWidth) {
		left = 0;
		right = iVideoInfo.iSizeInPixels.iWidth;
	}
	TInt offset = aRegion.iTop * stride + left * 2;
	TInt rowBytes = (right - left) * 2;
	TInt bytes = height * rowBytes;
	if (offset != iDmaOffset || bytes != iDmaBytes || rowBytes != iDmaRowBytes) {
		TDmaTransferConfig src(iVideoRamPhys + offset, KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
		TDmaTransferConfig dst(KHwPhysDifTxd, KDmaPhysAddr, KDmaAddrModeConstant);
		TDmaTransferArgs args(src, dst);
		args.iTransferCount = bytes;
		if (rowBytes != stride) {
			args.iPslRequestInfo = rowBytes;
			args.iSrcConfig.iPslTargetInfo = src.iAddr;
			args.iDstConfig.iPslTargetInfo = stride;
		}
		TInt r = iDmaRequest->Fragment(args);
		if (r != KErrNone) {
			iDmaBytes = 0;
			return r;
		}
		iDmaOffset = offset;
		iDmaBytes = bytes;
		iDmaRowBytes = rowBytes;
	}

	iPanel->StartFrame(iBus, left, aRegion.iTop, right, aRegion.iBottom);
	if (!iBus.StartFrameTransfer())
		return KErrTimedOut;
	TInt span = (height - 1) * stride + rowBytes;
	Cache::SyncMemoryBeforeDmaWrite(iChunk->LinearAddress() + offset, span, KVideoMapping);
	TInt r = iDmaRequest->Queue();
	if (r != KErrNone) {
		iBus.EndFrameTransfer();
		return r;
	}
	return KErrNone;
}

void DLcdPowerHandler::FrameSent(DDmaRequest::TResult aResult) {
	iFrameTimer.Cancel();
	iFrameDfc.Cancel();
	if (aResult != DDmaRequest::EOk) {
		Kern::Printf("LCD: DMA error");
		StopTransfer();
		RetryFrame();
		return;
	}

	iFrameInProgress = EFalse;
	if (!iBus.EndFrameTransfer()) {
		Kern::Printf("LCD: DIF timeout");
		RetryFrame();
		return;
	}
	if (!iPanelOn) {
		iPanel->SwitchOn(iBus);
		iPanelOn = ETrue;
		UpdateBacklight();
	}
	if (iPending.iBottom)
		SendFrame();
	else if (iRefreshMode == EPeriodicRefresh)
		iFrameTimer.OneShot(NKern::TimerTicks(KRefreshIntervalMs), iFrameDfc);
}

void DLcdPowerHandler::SplashScreen() {
	static const TUint16 KBars[] = {
		0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000
	};
	const TInt KBarCount = sizeof(KBars) / sizeof(KBars[0]);
	const TInt barsHeight = iVideoInfo.iSizeInPixels.iHeight * 3 / 4;

	TUint8* line = reinterpret_cast<TUint8*>(iVideoInfo.iVideoAddress + iVideoInfo.iOffsetToFirstPixel);
	for (TInt y = 0; y < iVideoInfo.iSizeInPixels.iHeight; ++y) {
		TUint16* pixel = reinterpret_cast<TUint16*>(line);
		for (TInt x = 0; x < iVideoInfo.iSizeInPixels.iWidth; ++x) {
			if (y < barsHeight) {
				pixel[x] = KBars[x * KBarCount / iVideoInfo.iSizeInPixels.iWidth];
			} else {
				TUint grey = x * 32 / iVideoInfo.iSizeInPixels.iWidth;
				pixel[x] = static_cast<TUint16>((grey << 11) | (grey << 6) | grey);
			}
		}
		line += iVideoInfo.iOffsetBetweenLines;
	}
}

TInt DLcdPowerHandler::SetContrast(TInt aContrast) {
	if (aContrast < KConfigLcdMinDisplayContrast || aContrast > KConfigLcdMaxDisplayContrast)
		return KErrArgument;
	iContrast = aContrast;
	return KErrNone;
}

TInt DLcdPowerHandler::SetBrightness(TInt aBrightness) {
	if (aBrightness < KConfigLcdMinDisplayBrightness || aBrightness > KConfigLcdMaxDisplayBrightness)
		return KErrArgument;
	iBrightness = aBrightness;
	iBacklightDfc.Enque();
	return KErrNone;
}

void DLcdPowerHandler::UpdateBacklight() {
	TInt percent = iPanelOn && iBacklightOn ? iBrightness * 100 / KConfigLcdMaxDisplayBrightness : 0;
	Pmic::SetLight(Pmic::EDisplayLight, percent);
}

void DLcdPowerHandler::ScreenInfo(TScreenInfoV01& aInfo) {
	aInfo.iWindowHandleValid = EFalse;
	aInfo.iWindowHandle = NULL;
	aInfo.iScreenAddressValid = ETrue;
	aInfo.iScreenAddress = reinterpret_cast<TAny*>(iChunk->LinearAddress());
	aInfo.iScreenSize.iWidth = iVideoInfo.iSizeInPixels.iWidth;
	aInfo.iScreenSize.iHeight = iVideoInfo.iSizeInPixels.iHeight;
}

TInt DLcdPowerHandler::StartFill(TThreadMessage& aMessage) {
	if (!iFillRequest) {
		TDmaChannel::SCreateInfo info;
		info.iCookie = EDmaChannelFill;
		info.iDesCount = KDmaDesCount;
		info.iDfcQ = iDfcQ;
		info.iDfcPriority = KDmaDfcPriority;
		TInt r = TDmaChannel::Open(info, iFillChannel);
		if (r != KErrNone)
			return r;
		iFillRequest = new DDmaRequest(*iFillChannel, fillDone, this);
		if (!iFillRequest) {
			iFillChannel->Close();
			return KErrNoMemory;
		}
	}

	TInt stride = iVideoInfo.iOffsetBetweenLines;
	TInt offset = aMessage.Int0() * stride;
	TInt bytes = (aMessage.Int1() - aMessage.Int0()) * stride;
	TUint32 pixel = aMessage.Int2();
	TLinAddr address = iChunk->LinearAddress() + offset;
	TPhysAddr physical = iVideoRamPhys + offset;
	// The DMA framework advances memory endpoints on each fragment. Keep the seed word fixed.
	TDmaTransferConfig src(physical, KDmaPhysAddr, KDmaAddrModeConstant);
	TDmaTransferConfig dst(physical + 4, KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
	TDmaTransferArgs args(src, dst);
	args.iTransferCount = bytes - 4;
	TInt r = iFillRequest->Fragment(args);
	if (r != KErrNone)
		return r;

	*reinterpret_cast<TUint32*>(address) = pixel | (pixel << 16);
	Cache::SyncMemoryBeforeDmaWrite(address, 4, KVideoMapping);
	Cache::SyncMemoryBeforeDmaRead(address + 4, bytes - 4, KVideoMapping);
	r = iFillRequest->Queue();
	if (r == KErrNone)
		iFillTimer.OneShot(NKern::TimerTicks(KFrameTimeoutMs), iFillTimeout);
	return r;
}

void DLcdPowerHandler::FillComplete(TInt aResult) {
	iFillTimer.Cancel();
	iFillTimeout.Cancel();
	if (aResult != KErrNone)
		iFillChannel->CancelAll();
	TThreadMessage* msg = static_cast<TThreadMessage*>(iMsgQ.iMessage);
	TInt stride = iVideoInfo.iOffsetBetweenLines;
	TLinAddr address = iChunk->LinearAddress() + msg->Int0() * stride;
	TInt bytes = (msg->Int1() - msg->Int0()) * stride;
	Cache::SyncMemoryAfterDmaRead(address + 4, bytes - 4, KVideoMapping);
	msg->Complete(aResult, ETrue);
}

void DLcdPowerHandler::HandleMsg() {
	TThreadMessage* msg = static_cast<TThreadMessage*>(iMsgQ.iMessage);
	switch (msg->iValue) {
		case ELcdOn:
			DisplayOn();
			break;
		case ELcdOff:
			DisplayOff();
			break;
		case ELcdDirectAccess:
			if (iRefreshMode == ENoDisplayClient) {
				iRefreshMode = EPeriodicRefresh;
				if (iDisplayOn && !iFrameInProgress && !iPending.iBottom)
					iFrameTimer.OneShot(NKern::TimerTicks(KRefreshIntervalMs), iFrameDfc);
			}
			break;
		case ELcdFill: {
			TInt r = StartFill(*msg);
			if (r != KErrNone)
				msg->Complete(r, ETrue);
			return;
		}
		case ELcdDirty:
		case ELcdUpdate:
			iRefreshMode = EExplicitRefresh;
			UpdateRegion(msg->Int0(), msg->Int1(), msg->Int2(), msg->Int3(), msg->iValue == ELcdDirty);
			break;
	}
	msg->Complete(KErrNone, ETrue);
}

void DLcdPowerHandler::SendMessage(TLcdMessage aMessage, TInt aFirstRow, TInt aEndRow, TInt aLeft, TInt aRight) {
	TThreadMessage& m = Kern::Message();
	m.iValue = aMessage;
	m.iArg[0] = reinterpret_cast<TAny*>(aFirstRow);
	m.iArg[1] = reinterpret_cast<TAny*>(aEndRow);
	m.iArg[2] = reinterpret_cast<TAny*>(aLeft);
	m.iArg[3] = reinterpret_cast<TAny*>(aRight);
	m.SendReceive(&iMsgQ);
}

TInt DLcdPowerHandler::HalFunction(TInt aFunction, TAny* a1, TAny* a2) {
	TInt r = KErrNone;
	switch (aFunction) {
		case EDisplayHalDirtyRect: {
			if (!a1)
				return KErrArgument;
			TDisplayDamage damage;
			kumemget(&damage, a1, sizeof(damage));
			if (damage.iLeft < 0 || damage.iRight <= damage.iLeft || damage.iRight > iVideoInfo.iSizeInPixels.iWidth ||
				damage.iTop < 0 || damage.iBottom <= damage.iTop || damage.iBottom > iVideoInfo.iSizeInPixels.iHeight)
				return KErrArgument;
			SendMessage(ELcdDirty, damage.iTop, damage.iBottom, damage.iLeft, damage.iRight);
			break;
		}
		case EDisplayHalDirtyRows: {
			TInt first = reinterpret_cast<TInt>(a1);
			TInt end = reinterpret_cast<TInt>(a2);
			if (first < 0 || end <= first || end > iVideoInfo.iSizeInPixels.iHeight)
				return KErrArgument;
			SendMessage(ELcdDirty, first, end);
			break;
		}
		case EDisplayHalFillRows: {
			TDisplayFill fill;
			kumemget(&fill, a1, sizeof(fill));
			if (fill.iFirst < 0 || fill.iEnd <= fill.iFirst || fill.iEnd > iVideoInfo.iSizeInPixels.iHeight)
				return KErrArgument;
			TThreadMessage& msg = Kern::Message();
			msg.iValue = ELcdFill;
			msg.iArg[0] = reinterpret_cast<TAny*>(fill.iFirst);
			msg.iArg[1] = reinterpret_cast<TAny*>(fill.iEnd);
			msg.iArg[2] = reinterpret_cast<TAny*>(fill.iPixel);
			return msg.SendReceive(&iMsgQ);
		}
		case EDisplayHalScreenInfo: {
			TPckgBuf<TScreenInfoV01> info;
			ScreenInfo(info());
			Kern::InfoCopy(*static_cast<TDes8*>(a1), info);
			break;
		}
		case EDisplayHalWsRegisterSwitchOnScreenHandling:
			iWsSwitchOnScreen = reinterpret_cast<TBool>(a1);
			break;
		case EDisplayHalWsSwitchOnScreen:
			SendMessage(ELcdOn);
			break;
		case EDisplayHalMaxDisplayContrast: {
			TInt contrast = KConfigLcdMaxDisplayContrast;
			kumemput32(a1, &contrast, sizeof(contrast));
			break;
		}
		case EDisplayHalSetDisplayContrast:
			if (!Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData,
					__PLATSEC_DIAGNOSTIC_STRING("Checked by Hal function EDisplayHalSetDisplayContrast")))
				return KErrPermissionDenied;
			r = SetContrast(reinterpret_cast<TInt>(a1));
			break;
		case EDisplayHalDisplayContrast:
			kumemput32(a1, &iContrast, sizeof(iContrast));
			break;
		case EDisplayHalMaxDisplayBrightness: {
			TInt brightness = KConfigLcdMaxDisplayBrightness;
			kumemput32(a1, &brightness, sizeof(brightness));
			break;
		}
		case EDisplayHalSetDisplayBrightness:
			if (!Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData,
					__PLATSEC_DIAGNOSTIC_STRING("Checked by Hal function EDisplayHalSetDisplayBrightness")))
				return KErrPermissionDenied;
			r = SetBrightness(reinterpret_cast<TInt>(a1));
			break;
		case EDisplayHalDisplayBrightness:
			kumemput32(a1, &iBrightness, sizeof(iBrightness));
			break;
		case EDisplayHalSetBacklightOn:
			if (!Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData,
					__PLATSEC_DIAGNOSTIC_STRING("Checked by Hal function EDisplayHalSetBacklightOn")))
				return KErrPermissionDenied;
			iBacklightOn = reinterpret_cast<TBool>(a1);
			iBacklightDfc.Enque();
			break;
		case EDisplayHalBacklightOn:
			kumemput32(a1, &iBacklightOn, sizeof(iBacklightOn));
			break;
		case EDisplayHalModeCount: {
			TInt count = KConfigLcdNumberOfDisplayModes;
			kumemput32(a1, &count, sizeof(count));
			break;
		}
		case EDisplayHalSetMode:
			if (!Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD,
					__PLATSEC_DIAGNOSTIC_STRING("Checked by Hal function EDisplayHalSetMode")))
				return KErrPermissionDenied;
			if (reinterpret_cast<TInt>(a1) != KConfigLcdDisplayMode)
				r = KErrArgument;
			break;
		case EDisplayHalMode:
			kumemput32(a1, &iVideoInfo.iDisplayMode, sizeof(iVideoInfo.iDisplayMode));
			break;
		case EDisplayHalSetPaletteEntry:
		case EDisplayHalPaletteEntry:
			r = KErrNotSupported;
			break;
		case EDisplayHalSetState:
			if (!Kern::CurrentThreadHasCapability(ECapabilityPowerMgmt,
					__PLATSEC_DIAGNOSTIC_STRING("Checked by Hal function EDisplayHalSetState")))
				return KErrPermissionDenied;
			SendMessage(a1 ? ELcdOn : ELcdOff);
			break;
		case EDisplayHalState:
			kumemput32(a1, &iDisplayOn, sizeof(iDisplayOn));
			break;
		case EDisplayHalColors: {
			TInt colors = KConfigLcdMaxDisplayColors;
			kumemput32(a1, &colors, sizeof(colors));
			break;
		}
		case EDisplayHalCurrentModeInfo: {
			TPckgBuf<TVideoInfoV01> info(iVideoInfo);
			Kern::InfoCopy(*static_cast<TDes8*>(a1), info);
			break;
		}
		case EDisplayHalSpecifiedModeInfo: {
			TInt mode;
			kumemget32(&mode, a1, sizeof(mode));
			if (mode != KConfigLcdDisplayMode)
				return KErrArgument;
			TPckgBuf<TVideoInfoV01> info(iVideoInfo);
			Kern::InfoCopy(*static_cast<TDes8*>(a2), info);
			break;
		}
		case EDisplayHalSecure: {
			TBool secure = EFalse;
			kumemput32(a1, &secure, sizeof(secure));
			break;
		}
		default:
			r = KErrNotSupported;
			break;
	}
	if (iRefreshMode == ENoDisplayClient && r == KErrNone) {
		if (aFunction == EDisplayHalScreenInfo || aFunction == EDisplayHalCurrentModeInfo ||
			aFunction == EDisplayHalSpecifiedModeInfo) {
			SendMessage(ELcdDirectAccess);
		}
	}
	return r;
}

EXPORT_C void DisplayFrame::GetInfo(TVideoInfoV01& aInfo) {
	aInfo = TheLcdPowerHandler->iVideoInfo;
}

EXPORT_C void DisplayFrame::Update(TInt aFirstRow, TInt aEndRow) {
	TheLcdPowerHandler->SendMessage(ELcdUpdate, aFirstRow, aEndRow);
}

EXPORT_C void DisplayFrame::UpdateRect(const TDisplayDamage& aDamage) {
	TheLcdPowerHandler->SendMessage(ELcdUpdate, aDamage.iTop, aDamage.iBottom, aDamage.iLeft, aDamage.iRight);
}

DECLARE_STANDARD_EXTENSION() {
	__KTRACE_OPT(KPOWER, Kern::Printf("Starting LCD power manager"));
	DLcdPowerHandler* handler = new DLcdPowerHandler;
	if (handler == NULL)
		return KErrNoMemory;
	TInt r = handler->Create();
	if (r == KErrNone)
		TheLcdPowerHandler = handler;
	return r;
}
