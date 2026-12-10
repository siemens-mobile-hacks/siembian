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

// Clients draw into the frame buffer without telling the driver, so it goes to the panel periodically
const TInt KFrameIntervalMs = 40;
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
	void SendFrame();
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
	void WsSwitchScreen(TBool aOn);
	void ScreenInfo(TScreenInfoV01& aInfo);
	TInt SetContrast(TInt aContrast);
	TInt SetBrightness(TInt aBrightness);
	void SplashScreen();
private:
	MDisplayPanel* iPanel;
	TDifBus iBus;
	TCpuClockVote iCpuVote;
	TInt iFrameSize;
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
	static_cast<DLcdPowerHandler*>(aPtr)->SendFrame();
}

static void backlightDfc(TAny* aPtr) {
	static_cast<DLcdPowerHandler*>(aPtr)->UpdateBacklight();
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
	iFrameSize = offsetBetweenLines * geometry.iHeight;

	r = Kern::DynamicDfcQCreate(iDfcQ, KLcdDfcQPriority, KLitLcd);
	if (r != KErrNone)
		return r;

	TInt videoRamSize = Kern::RoundToPageSize(iFrameSize);
	NKern::ThreadEnterCS();
	r = Epoc::AllocPhysicalRam(videoRamSize, iVideoRamPhys);
	if (r == KErrNone)
		r = DPlatChunkHw::New(iChunk, iVideoRamPhys, videoRamSize, EMapAttrUserRw | EMapAttrBufferedC);
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		return r;

	TDmaChannel::SCreateInfo dmaInfo;
	dmaInfo.iCookie = EDmaChannelDifTx;
	dmaInfo.iDesCount = KDmaDesCount;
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
	iFrameDfc.Enque();
}

// The panel keeps showing the last frame: nothing in the BSP tests turns it off yet
void DLcdPowerHandler::PowerDownLcd() {
	iFrameTimer.Cancel();
	iFrameDfc.Cancel();
	if (iFrameInProgress)
		iDmaChannel->CancelAll();
	iFrameInProgress = EFalse;
	iBus.EndFrameTransfer();
	iPanelOn = EFalse;
	UpdateBacklight();
	iPanel->SwitchOff(iBus);
	iCpuVote.Release();
}

void DLcdPowerHandler::SendFrame() {
	if (!iDisplayOn || iFrameInProgress)
		return;

	iPanel->StartFrame(iBus);

	TDmaTransferConfig src(iVideoRamPhys, KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
	TDmaTransferConfig dst(KHwPhysDifTxd, KDmaPhysAddr, KDmaAddrModeConstant);
	TDmaTransferArgs args(src, dst);
	args.iTransferCount = iFrameSize;
	TInt r = iDmaRequest->Fragment(args);
	if (r != KErrNone) {
		__KTRACE_OPT(KPANIC, Kern::Printf("LCD: DMA fragment failed %d", r));
		return;
	}

	iBus.StartFrameTransfer();
	Cache::SyncMemoryBeforeDmaWrite(iChunk->LinearAddress(), iFrameSize);
	iFrameInProgress = ETrue;
	iDmaRequest->Queue();
	iBus.RequestFrameData();
}

void DLcdPowerHandler::FrameSent(DDmaRequest::TResult aResult) {
	iFrameInProgress = EFalse;
	iBus.EndFrameTransfer();
	if (aResult != DDmaRequest::EOk) {
		__KTRACE_OPT(KPANIC, Kern::Printf("LCD: frame DMA failed"));
	} else if (!iPanelOn) {
		iPanel->SwitchOn(iBus);
		iPanelOn = ETrue;
		UpdateBacklight();
	}
	if (iDisplayOn)
		iFrameTimer.OneShot(NKern::TimerTicks(KFrameIntervalMs), iFrameDfc);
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

void DLcdPowerHandler::HandleMsg() {
	TMessageBase* msg = iMsgQ.iMessage;
	if (msg == NULL)
		return;
	if (msg->iValue)
		DisplayOn();
	else
		DisplayOff();
	msg->Complete(KErrNone, ETrue);
}

void DLcdPowerHandler::WsSwitchScreen(TBool aOn) {
	TThreadMessage& m = Kern::Message();
	m.iValue = aOn;
	m.SendReceive(&iMsgQ);
}

TInt DLcdPowerHandler::HalFunction(TInt aFunction, TAny* a1, TAny* a2) {
	TInt r = KErrNone;
	switch (aFunction) {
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
			WsSwitchScreen(ETrue);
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
			WsSwitchScreen(reinterpret_cast<TBool>(a1));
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
	return r;
}

EXPORT_C void DisplayFrame::GetInfo(TVideoInfoV01& aInfo) {
	aInfo = TheLcdPowerHandler->iVideoInfo;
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
