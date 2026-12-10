// PMB8876 (S-Gold2) LCD extension for the EL71, after template_variant/specific/lcd.cpp: a 240x320 RGB565
// frame buffer in RAM that DMA copies through the display interface (DIF) into the JBT6K71 panel controller.
//
// The pins, the DIF set-up and the JBT6K71 start-up follow the hardware-validated pmb887x-emu BSP tests
// (bsp/unit/dif-v2/lcd-transport.c, bsp/unit/lcd/jbt6k71.c). The frame transfer follows the EL71 firmware
// (traced with --trace-io DIF,DMAC): four bus bytes per 32-bit word, with the DIF bit multiplexer swapping
// the bytes of each 16-bit pixel so that the panel gets the high byte first.

#include <videodriver.h>
#include <kernel/kernel.h>
#include <kernel/kern_priv.h>
#include <kernel/kpower.h>
#include <kernel/cache.h>
#include <assp.h>
#include <drivers/dma.h>
#include <pmb8876.h>
#include <pmb8876_dma.h>

const TUint32 KModClcRmc1 = 0x00000100;

// GPIO
const TUint KHoGpioClc = 0x00;
const TUint KHoGpioPin = 0x20;					// one word per pin
const TUint32 KGpioIsAlt0 = 0x00000001;
const TUint32 KGpioOsAlt0 = 0x00000010;
const TUint32 KGpioPsManual = 0x00000100;
const TUint32 KGpioDataHigh = 0x00000200;
const TUint32 KGpioDirOut = 0x00000400;
const TUint32 KGpioPdpuPulldown = 0x00004000;
const TUint32 KGpioDifControl = KGpioIsAlt0 | KGpioOsAlt0 | KGpioDataHigh;
const TUint32 KGpioDifData = KGpioIsAlt0 | KGpioOsAlt0 | KGpioPdpuPulldown;

enum TDifPin
	{
	EGpioDifD2 = 23,
	EGpioDifD0 = 24,
	EGpioDifCd = 25,
	EGpioDifCs1 = 26,
	EGpioDifReset1 = 27,
	EGpioDifD1 = 30,
	EGpioDifD3 = 91,
	EGpioDifD4 = 92,
	EGpioDifD5 = 93,
	EGpioDifD6 = 94,
	EGpioDifD7 = 95,
	EGpioDifWr = 97,
	EGpioDifRd = 98,
	EGpioDifVd = 100
	};

// DIF
const TUint KHoDifClc = 0x00;
const TUint KHoDifRunCtrl = 0x10;
const TUint KHoDifCon = 0x20;
const TUint KHoDifPerReg = 0x24;
const TUint KHoDifCsReg = 0x28;
const TUint KHoDifLcdTim1 = 0x2C;
const TUint KHoDifLcdTim2 = 0x30;
const TUint KHoDifStat = 0x38;
const TUint KHoDifBmReg0 = 0x50;				// DIF_BMREG0 to DIF_BMREG5, one word each
const TUint KHoDifTxFifoCfg = 0xA0;
const TUint KHoDifImsc = 0xC4;
const TUint KHoDifIsr = 0xD0;
const TUint KHoDifDmae = 0xD4;
const TUint KHoDifTxd = 0x8000;

const TUint32 KDifRunCtrlRun = 0x00000001;
const TUint32 KDifPerRegParallel = 0x00000001;
const TUint32 KDifCsRegCd = 0x00000001;
const TUint32 KDifCsRegCs1 = 0x00000002;
const TUint32 KDifCsRegBsConf1x8 = 0x00000010;
const TUint32 KDifCsRegBsConf4x8 = 0x00000070;
const TUint32 KDifLcdTim1Write = 0x00000400;
const TUint32 KDifLcdTim2Write = 0x02000400;
const TUint32 KDifStatBsy = 0x00000001;
const TUint32 KDifTxFifoCfgTxbs8Word = 0x00000003;
const TUint32 KDifTxFifoCfgTxfa4 = 0x00000200;
const TUint32 KDifTxFifoCfgTxfc = 0x00010000;
const TUint32 KDifTxBreq = 0x00000080;			// TXBREQ in DIF_IMSC, DIF_ISR and DIF_DMAE

const TInt KDifBmRegCount = 6;
static const TUint32 KDifBmRegIdentity[KDifBmRegCount] =
	{
	0x14830820, 0x2D4920E6, 0x460F39AC, 0x5ED55272, 0x779B6B38, 0x000003FE
	};
// Output bits 0-7 from input bits 8-15 and back, the same for bits 16-31: the EL71 firmware's frame map
static const TUint32 KDifBmRegPixelByteSwap[KDifBmRegCount] =
	{
	0x358B2928, 0x0C4101EE, 0x670718A4, 0x7FDD737A, 0x56934A30, 0x000002F6
	};

// JBT6K71 registers
enum TJbtRegister
	{
	EJbtOscillation = 0x000,
	EJbtDriverOutputControl = 0x001,
	EJbtLcdDrivingSignal = 0x002,
	EJbtEntryMode = 0x003,
	EJbtDisplayMode1 = 0x007,
	EJbtFrFrequencyAdjustment = 0x00D,
	EJbtLtpsControl1 = 0x012,
	EJbtLtpsControl2 = 0x013,
	EJbtAmplifierCapability = 0x01C,
	EJbtMode = 0x01D,
	EJbtDisplayControl = 0x100,
	EJbtAutoManagementControl = 0x101,
	EJbtPowerSupplyControl1 = 0x102,
	EJbtPowerSupplyControl2 = 0x103,
	EJbtPowerSupplyControl4 = 0x105,
	EJbtRamAddressLow = 0x200,
	EJbtRamAddressHigh = 0x201,
	EJbtGramData = 0x202,
	EJbtGrayScale1 = 0x300,
	EJbtGrayScale2 = 0x301,
	EJbtGrayScale3 = 0x302,
	EJbtGrayScale4 = 0x303,
	EJbtGrayScale5 = 0x304,
	EJbtBlueOffset = 0x305,
	EJbtScreen1DriveStart = 0x402,
	EJbtScreen1DriveEnd = 0x403,
	EJbtHorizontalRamStart = 0x406,
	EJbtHorizontalRamEnd = 0x407,
	EJbtVerticalRamStart = 0x408,
	EJbtVerticalRamEnd = 0x409
	};

struct TJbtRegisterValue
	{
	TUint16 iIndex;
	TUint16 iValue;
	};

static const TJbtRegisterValue KJbtInitialState[] =
	{
	{EJbtOscillation, 0x0001},
	{EJbtDriverOutputControl, 0x0027},
	{EJbtLcdDrivingSignal, 0x0200},
	{EJbtEntryMode, 0x0120},
	{EJbtDisplayMode1, 0x4004},
	{EJbtFrFrequencyAdjustment, 0x0011},
	{EJbtLtpsControl1, 0x0303},
	{EJbtLtpsControl2, 0x0102},
	{EJbtAmplifierCapability, 0x0000},
	{EJbtPowerSupplyControl1, 0x00F6},
	{EJbtPowerSupplyControl2, 0x0007},
	{EJbtPowerSupplyControl4, 0x0111},
	{EJbtGrayScale1, 0x0200},
	{EJbtGrayScale2, 0x0002},
	{EJbtGrayScale3, 0x0000},
	{EJbtGrayScale4, 0x0300},
	{EJbtGrayScale5, 0x0700},
	{EJbtBlueOffset, 0x0070},
	{EJbtScreen1DriveStart, 0x0000},
	{EJbtScreen1DriveEnd, 0x013F},
	{EJbtHorizontalRamStart, 0x0000},
	{EJbtHorizontalRamEnd, 0x00EF},
	{EJbtVerticalRamStart, 0x0000},
	{EJbtVerticalRamEnd, 0x013F},
	{EJbtRamAddressLow, 0x00EF},
	{EJbtRamAddressHigh, 0x0000}
	};

// With ENTRY_MODE 0x0120 the address counter starts each frame at the right end of the first line
const TUint16 KJbtFrameStartX = 0x00EF;
const TUint16 KJbtFrameStartY = 0x0000;

const TInt KConfigLcdWidth = 240;
const TInt KConfigLcdHeight = 320;
const TInt KConfigLcdBitsPerPixel = 16;
const TInt KConfigLcdOffsetBetweenLines = KConfigLcdWidth * KConfigLcdBitsPerPixel / 8;
const TInt KConfigLcdFrameSize = KConfigLcdOffsetBetweenLines * KConfigLcdHeight;
const TInt KConfigLcdMaxDisplayColors = 65536;
// No source at hand gives the size of the EL71 panel: this assumes a 2.2 inch 3:4 panel
const TInt KConfigLcdWidthInTwips = 1901;
const TInt KConfigLcdHeightInTwips = 2534;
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

NONSHARABLE_CLASS(DLcdPowerHandler) : public DPowerHandler
	{
public:
	DLcdPowerHandler();
	TInt Create();
	TInt HalFunction(TInt aFunction, TAny* a1, TAny* a2);
	void HandleMsg();
	void DisplayOn();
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
	static void WriteGpio(TInt aPin, TUint32 aControl);
	static void SetGpioOutput(TInt aPin, TBool aHigh);
	static void WaitDifIdle();
	static void SetDifTransfer(TUint32 aCsReg, TUint32 aTxFifoCfg, const TUint32* aBmReg);
	static void WriteDifByte(TBool aCommand, TUint8 aValue);
	static void WriteJbtCommand(TUint16 aCommand);
	static void WriteJbtRegister(TUint16 aIndex, TUint16 aValue);
	static void InitialiseDif();
	static void ResetPanel();
	static void SyncParallelInterface();
	static void InitialisePanel();
private:
	TDynamicDfcQue* iDfcQ;
	TMessageQue iMsgQ;
	TDfc iPowerUpDfc;
	TDfc iPowerDownDfc;
	TDfc iDisplayOnDfc;
	TDfc iFrameDfc;
	NTimer iFrameTimer;
	DPlatChunkHw* iChunk;
	TPhysAddr iVideoRamPhys;
	TVideoInfoV01 iVideoInfo;
	TDmaChannel* iDmaChannel;
	DDmaRequest* iDmaRequest;
	TBool iDisplayOn;
	TBool iFrameInProgress;
	TBool iWsSwitchOnScreen;
	TBool iBacklightOn;
	TInt iContrast;
	TInt iBrightness;
	};

static TInt halFunction(TAny* aPtr, TInt aFunction, TAny* a1, TAny* a2)
	{
	return static_cast<DLcdPowerHandler*>(aPtr)->HalFunction(aFunction, a1, a2);
	}

static void rxMsg(TAny* aPtr)
	{
	static_cast<DLcdPowerHandler*>(aPtr)->HandleMsg();
	}

static void powerUpDfc(TAny* aPtr)
	{
	static_cast<DLcdPowerHandler*>(aPtr)->PowerUpDfc();
	}

static void powerDownDfc(TAny* aPtr)
	{
	static_cast<DLcdPowerHandler*>(aPtr)->PowerDownDfc();
	}

static void displayOnDfc(TAny* aPtr)
	{
	static_cast<DLcdPowerHandler*>(aPtr)->DisplayOn();
	}

static void frameDfc(TAny* aPtr)
	{
	static_cast<DLcdPowerHandler*>(aPtr)->SendFrame();
	}

static void frameSent(DDmaRequest::TResult aResult, TAny* aPtr)
	{
	static_cast<DLcdPowerHandler*>(aPtr)->FrameSent(aResult);
	}

DLcdPowerHandler::DLcdPowerHandler()
	: DPowerHandler(KLitLcd),
	iMsgQ(rxMsg, this, NULL, 1),
	iPowerUpDfc(powerUpDfc, this, 6),
	iPowerDownDfc(powerDownDfc, this, 7),
	iDisplayOnDfc(displayOnDfc, this, 5),
	iFrameDfc(frameDfc, this, 4),
	iContrast(KConfigInitialDisplayContrast),
	iBrightness(KConfigInitialDisplayBrightness)
	{
	}

TInt DLcdPowerHandler::Create()
	{
	TInt r = Kern::DynamicDfcQCreate(iDfcQ, KLcdDfcQPriority, KLitLcd);
	if (r != KErrNone)
		return r;

	TInt videoRamSize = Kern::RoundToPageSize(KConfigLcdFrameSize);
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

	iVideoInfo.iSizeInPixels.iWidth = KConfigLcdWidth;
	iVideoInfo.iSizeInPixels.iHeight = KConfigLcdHeight;
	iVideoInfo.iSizeInTwips.iWidth = KConfigLcdWidthInTwips;
	iVideoInfo.iSizeInTwips.iHeight = KConfigLcdHeightInTwips;
	iVideoInfo.iIsMono = EFalse;
	iVideoInfo.iIsPalettized = EFalse;
	iVideoInfo.iBitsPerPixel = KConfigLcdBitsPerPixel;
	iVideoInfo.iVideoAddress = iChunk->LinearAddress();
	iVideoInfo.iOffsetToFirstPixel = 0;
	iVideoInfo.iOffsetBetweenLines = KConfigLcdOffsetBetweenLines;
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
	iMsgQ.SetDfcQ(iDfcQ);
	iMsgQ.Receive();
	Add();
	iDisplayOnDfc.Enque();
	return KErrNone;
	}

void DLcdPowerHandler::DisplayOn()
	{
	if (iDisplayOn)
		return;
	iDisplayOn = ETrue;
	PowerUpLcd();
	}

void DLcdPowerHandler::DisplayOff()
	{
	if (!iDisplayOn)
		return;
	iDisplayOn = EFalse;
	PowerDownLcd();
	}

void DLcdPowerHandler::PowerUpDfc()
	{
	DisplayOn();
	PowerUpDone();
	}

void DLcdPowerHandler::PowerDownDfc()
	{
	DisplayOff();
	PowerDownDone();
	}

void DLcdPowerHandler::PowerDown(TPowerState)
	{
	iPowerDownDfc.Enque();
	}

void DLcdPowerHandler::PowerUp()
	{
	iPowerUpDfc.Enque();
	}

void DLcdPowerHandler::PowerUpLcd()
	{
	InitialiseDif();
	ResetPanel();
	InitialisePanel();
	iFrameDfc.Enque();
	}

// The panel keeps showing the last frame: nothing in the BSP tests turns it off yet
void DLcdPowerHandler::PowerDownLcd()
	{
	iFrameTimer.Cancel();
	iFrameDfc.Cancel();
	if (iFrameInProgress)
		iDmaChannel->CancelAll();
	iFrameInProgress = EFalse;
	SetDifTransfer(KDifCsRegCs1 | KDifCsRegBsConf1x8, KDifTxFifoCfgTxbs8Word | KDifTxFifoCfgTxfa4 |
		KDifTxFifoCfgTxfc, KDifBmRegIdentity);
	}

// Point the panel at the start of its memory, then let DMA move the whole frame buffer as 32-bit words
void DLcdPowerHandler::SendFrame()
	{
	if (!iDisplayOn || iFrameInProgress)
		return;

	WriteJbtRegister(EJbtRamAddressLow, KJbtFrameStartX);
	WriteJbtRegister(EJbtRamAddressHigh, KJbtFrameStartY);
	WriteJbtCommand(EJbtGramData);

	TDmaTransferConfig src(iVideoRamPhys, KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
	TDmaTransferConfig dst(KHwPhysDif + KHoDifTxd, KDmaPhysAddr, KDmaAddrModeConstant);
	TDmaTransferArgs args(src, dst);
	args.iTransferCount = KConfigLcdFrameSize;
	TInt r = iDmaRequest->Fragment(args);
	if (r != KErrNone)
		{
		__KTRACE_OPT(KPANIC, Kern::Printf("LCD: DMA fragment failed %d", r));
		return;
		}

	SetDifTransfer(KDifCsRegCs1 | KDifCsRegBsConf4x8, KDifTxFifoCfgTxbs8Word | KDifTxFifoCfgTxfa4,
		KDifBmRegPixelByteSwap);
	AsspRegister::Write32(KHwBaseDif + KHoDifImsc, KDifTxBreq);
	AsspRegister::Write32(KHwBaseDif + KHoDifDmae, KDifTxBreq);
	Cache::SyncMemoryBeforeDmaWrite(iChunk->LinearAddress(), KConfigLcdFrameSize);
	iFrameInProgress = ETrue;
	iDmaRequest->Queue();
	AsspRegister::Write32(KHwBaseDif + KHoDifIsr, KDifTxBreq);
	}

void DLcdPowerHandler::FrameSent(DDmaRequest::TResult aResult)
	{
	iFrameInProgress = EFalse;
	AsspRegister::Write32(KHwBaseDif + KHoDifDmae, 0);
	AsspRegister::Write32(KHwBaseDif + KHoDifImsc, 0);
	SetDifTransfer(KDifCsRegCs1 | KDifCsRegBsConf1x8, KDifTxFifoCfgTxbs8Word | KDifTxFifoCfgTxfa4 |
		KDifTxFifoCfgTxfc, KDifBmRegIdentity);
	if (aResult != DDmaRequest::EOk)
		{
		__KTRACE_OPT(KPANIC, Kern::Printf("LCD: frame DMA failed"));
		}
	if (iDisplayOn)
		iFrameTimer.OneShot(NKern::TimerTicks(KFrameIntervalMs), iFrameDfc);
	}

void DLcdPowerHandler::WriteGpio(TInt aPin, TUint32 aControl)
	{
	AsspRegister::Write32(KHwBaseGpio + KHoGpioPin + aPin * 4, aControl);
	}

void DLcdPowerHandler::SetGpioOutput(TInt aPin, TBool aHigh)
	{
	WriteGpio(aPin, KGpioPsManual | KGpioDirOut | (aHigh ? KGpioDataHigh : 0));
	}

void DLcdPowerHandler::WaitDifIdle()
	{
	while (AsspRegister::Read32(KHwBaseDif + KHoDifStat) & KDifStatBsy)
		{
		}
	}

// The DIF takes a new configuration only while it is stopped
void DLcdPowerHandler::SetDifTransfer(TUint32 aCsReg, TUint32 aTxFifoCfg, const TUint32* aBmReg)
	{
	WaitDifIdle();
	AsspRegister::Write32(KHwBaseDif + KHoDifRunCtrl, 0);
	AsspRegister::Write32(KHwBaseDif + KHoDifTxFifoCfg, aTxFifoCfg);
	AsspRegister::Write32(KHwBaseDif + KHoDifCsReg, aCsReg);
	for (TInt i = 0; i < KDifBmRegCount; ++i)
		AsspRegister::Write32(KHwBaseDif + KHoDifBmReg0 + i * 4, aBmReg[i]);
	AsspRegister::Write32(KHwBaseDif + KHoDifRunCtrl, KDifRunCtrlRun);
	}

void DLcdPowerHandler::WriteDifByte(TBool aCommand, TUint8 aValue)
	{
	WaitDifIdle();
	AsspRegister::Write32(KHwBaseDif + KHoDifRunCtrl, 0);
	AsspRegister::Write32(KHwBaseDif + KHoDifCsReg, KDifCsRegCs1 | KDifCsRegBsConf1x8 | (aCommand ? KDifCsRegCd : 0));
	AsspRegister::Write32(KHwBaseDif + KHoDifRunCtrl, KDifRunCtrlRun);
	AsspRegister::Write32(KHwBaseDif + KHoDifTxd, aValue);
	WaitDifIdle();
	}

void DLcdPowerHandler::WriteJbtCommand(TUint16 aCommand)
	{
	WriteDifByte(ETrue, aCommand >> 8);
	WriteDifByte(ETrue, aCommand & 0xFF);
	}

void DLcdPowerHandler::WriteJbtRegister(TUint16 aIndex, TUint16 aValue)
	{
	WriteJbtCommand(aIndex);
	WriteDifByte(EFalse, aValue >> 8);
	WriteDifByte(EFalse, aValue & 0xFF);
	}

void DLcdPowerHandler::InitialiseDif()
	{
	AsspRegister::Write32(KHwBaseGpio + KHoGpioClc, KModClcRmc1);
	WriteGpio(EGpioDifCd, KGpioDifControl);
	WriteGpio(EGpioDifCs1, KGpioDifControl);
	WriteGpio(EGpioDifWr, KGpioDifControl);
	WriteGpio(EGpioDifRd, KGpioDifControl);
	WriteGpio(EGpioDifD0, KGpioIsAlt0 | KGpioOsAlt0);
	WriteGpio(EGpioDifD1, KGpioDifData);
	WriteGpio(EGpioDifD2, KGpioDifData);
	WriteGpio(EGpioDifD3, KGpioDifData);
	WriteGpio(EGpioDifD4, KGpioDifData);
	WriteGpio(EGpioDifD5, KGpioDifData);
	WriteGpio(EGpioDifD6, KGpioDifData);
	WriteGpio(EGpioDifD7, KGpioDifData);
	WriteGpio(EGpioDifVd, KGpioPsManual);
	SetGpioOutput(EGpioDifReset1, EFalse);

	AsspRegister::Write32(KHwBaseDif + KHoDifClc, KModClcRmc1);
	AsspRegister::Write32(KHwBaseDif + KHoDifRunCtrl, 0);
	AsspRegister::Write32(KHwBaseDif + KHoDifCon, 0);
	AsspRegister::Write32(KHwBaseDif + KHoDifPerReg, KDifPerRegParallel);
	AsspRegister::Write32(KHwBaseDif + KHoDifLcdTim1, KDifLcdTim1Write);
	AsspRegister::Write32(KHwBaseDif + KHoDifLcdTim2, KDifLcdTim2Write);
	SetDifTransfer(KDifCsRegCs1 | KDifCsRegCd | KDifCsRegBsConf1x8, KDifTxFifoCfgTxbs8Word | KDifTxFifoCfgTxfa4 |
		KDifTxFifoCfgTxfc, KDifBmRegIdentity);
	}

void DLcdPowerHandler::ResetPanel()
	{
	SetGpioOutput(EGpioDifReset1, EFalse);
	NKern::Sleep(NKern::TimerTicks(10));
	SetGpioOutput(EGpioDifReset1, ETrue);
	NKern::Sleep(NKern::TimerTicks(10));
	}

// Four zero data bytes with CD low and RD high, both driven by hand, synchronise the 8-bit interface
void DLcdPowerHandler::SyncParallelInterface()
	{
	SetGpioOutput(EGpioDifCd, EFalse);
	SetGpioOutput(EGpioDifRd, ETrue);
	for (TInt i = 0; i < 4; ++i)
		WriteDifByte(EFalse, 0);
	SetGpioOutput(EGpioDifCd, ETrue);
	SetGpioOutput(EGpioDifRd, EFalse);
	WriteGpio(EGpioDifCd, KGpioDifControl);
	WriteGpio(EGpioDifRd, KGpioIsAlt0 | KGpioOsAlt0);
	}

void DLcdPowerHandler::InitialisePanel()
	{
	for (TInt i = 0; i < 3; ++i)
		{
		WriteJbtCommand(EJbtOscillation);
		NKern::Sleep(NKern::TimerTicks(1));
		}
	WriteJbtRegister(0x05FF, 0x0000);
	SyncParallelInterface();
	WriteJbtRegister(EJbtMode, 0x0005);
	NKern::Sleep(NKern::TimerTicks(1));
	for (TUint i = 0; i < sizeof(KJbtInitialState) / sizeof(KJbtInitialState[0]); ++i)
		WriteJbtRegister(KJbtInitialState[i].iIndex, KJbtInitialState[i].iValue);
	WriteJbtRegister(EJbtDisplayControl, 0xC010);
	NKern::Sleep(NKern::TimerTicks(30));
	WriteJbtRegister(EJbtAutoManagementControl, 0x0001);
	WriteJbtRegister(EJbtDisplayControl, 0xF7FE);
	}

// Eight vertical bars of the primary colours, black and white, over a horizontal grey ramp
void DLcdPowerHandler::SplashScreen()
	{
	static const TUint16 KBars[] =
		{
		0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000
		};
	const TInt KBarCount = sizeof(KBars) / sizeof(KBars[0]);
	const TInt KBarsHeight = KConfigLcdHeight * 3 / 4;

	TUint8* line = reinterpret_cast<TUint8*>(iVideoInfo.iVideoAddress + iVideoInfo.iOffsetToFirstPixel);
	for (TInt y = 0; y < KConfigLcdHeight; ++y)
		{
		TUint16* pixel = reinterpret_cast<TUint16*>(line);
		for (TInt x = 0; x < KConfigLcdWidth; ++x)
			{
			if (y < KBarsHeight)
				{
				pixel[x] = KBars[x * KBarCount / KConfigLcdWidth];
				}
			else
				{
				TUint grey = x * 32 / KConfigLcdWidth;
				pixel[x] = static_cast<TUint16>((grey << 11) | (grey << 6) | grey);
				}
			}
		line += iVideoInfo.iOffsetBetweenLines;
		}
	}

TInt DLcdPowerHandler::SetContrast(TInt aContrast)
	{
	if (aContrast < KConfigLcdMinDisplayContrast || aContrast > KConfigLcdMaxDisplayContrast)
		return KErrArgument;
	iContrast = aContrast;
	return KErrNone;
	}

TInt DLcdPowerHandler::SetBrightness(TInt aBrightness)
	{
	if (aBrightness < KConfigLcdMinDisplayBrightness || aBrightness > KConfigLcdMaxDisplayBrightness)
		return KErrArgument;
	iBrightness = aBrightness;
	return KErrNone;
	}

void DLcdPowerHandler::ScreenInfo(TScreenInfoV01& aInfo)
	{
	aInfo.iWindowHandleValid = EFalse;
	aInfo.iWindowHandle = NULL;
	aInfo.iScreenAddressValid = ETrue;
	aInfo.iScreenAddress = reinterpret_cast<TAny*>(iChunk->LinearAddress());
	aInfo.iScreenSize.iWidth = KConfigLcdWidth;
	aInfo.iScreenSize.iHeight = KConfigLcdHeight;
	}

void DLcdPowerHandler::HandleMsg()
	{
	TMessageBase* msg = iMsgQ.iMessage;
	if (msg == NULL)
		return;
	if (msg->iValue)
		DisplayOn();
	else
		DisplayOff();
	msg->Complete(KErrNone, ETrue);
	}

// Block the calling thread until the LCD thread has switched the display
void DLcdPowerHandler::WsSwitchScreen(TBool aOn)
	{
	TThreadMessage& m = Kern::Message();
	m.iValue = aOn;
	m.SendReceive(&iMsgQ);
	}

TInt DLcdPowerHandler::HalFunction(TInt aFunction, TAny* a1, TAny* a2)
	{
	TInt r = KErrNone;
	switch (aFunction)
		{
		case EDisplayHalScreenInfo:
			{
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
		case EDisplayHalMaxDisplayContrast:
			{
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
		case EDisplayHalMaxDisplayBrightness:
			{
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
			break;
		case EDisplayHalBacklightOn:
			kumemput32(a1, &iBacklightOn, sizeof(iBacklightOn));
			break;
		case EDisplayHalModeCount:
			{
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
		case EDisplayHalColors:
			{
			TInt colors = KConfigLcdMaxDisplayColors;
			kumemput32(a1, &colors, sizeof(colors));
			break;
			}
		case EDisplayHalCurrentModeInfo:
			{
			TPckgBuf<TVideoInfoV01> info(iVideoInfo);
			Kern::InfoCopy(*static_cast<TDes8*>(a1), info);
			break;
			}
		case EDisplayHalSpecifiedModeInfo:
			{
			TInt mode;
			kumemget32(&mode, a1, sizeof(mode));
			if (mode != KConfigLcdDisplayMode)
				return KErrArgument;
			TPckgBuf<TVideoInfoV01> info(iVideoInfo);
			Kern::InfoCopy(*static_cast<TDes8*>(a2), info);
			break;
			}
		case EDisplayHalSecure:
			{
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

DECLARE_STANDARD_EXTENSION()
	{
	__KTRACE_OPT(KPOWER, Kern::Printf("Starting LCD power manager"));
	DLcdPowerHandler* handler = new DLcdPowerHandler;
	if (handler == NULL)
		return KErrNoMemory;
	return handler->Create();
	}
