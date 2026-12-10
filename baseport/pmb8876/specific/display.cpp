#include <videodriver.h>
#include <kernel/kernel.h>
#include <kernel/kern_priv.h>
#include <kernel/kpower.h>
#include <kernel/cache.h>
#include <assp.h>
#include <drivers/dma.h>
#include <pmb8876.h>
#include <pmb8876_dma.h>
#include <siemens_board.h>

const TUint32 KModClcRmc1 = 1 << MOD_CLC_RMC_SHIFT;

const TUint32 KGpioDifControl = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_DATA_HIGH;
const TUint32 KGpioDifData = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_PDPU_PULLDOWN;

const TUint32 KDifLcdTim1Write = 4 << DIF_LCDTIM1_ACCESSCYCLE_SHIFT;
const TUint32 KDifLcdTim2Write = (4 << DIF_LCDTIM2_CSDEACT_SHIFT) | (2 << DIF_LCDTIM2_WRRDDEACT_SHIFT);
const TUint32 KDifTxFifoCfgPio = DIF_TXFIFO_CFG_TXBS_8_WORD | DIF_TXFIFO_CFG_TXFA_4 | DIF_TXFIFO_CFG_TXFC;
const TUint32 KDifTxFifoCfgDma = DIF_TXFIFO_CFG_TXBS_8_WORD | DIF_TXFIFO_CFG_TXFA_4;

const TUint32 KGpioOutput = GPIO_PS_MANUAL | GPIO_DIR_OUT;
const TUint32 KGpioInput = GPIO_PS_MANUAL | GPIO_DIR_IN;
const TUint32 KGpioDifAlt = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT;
const TInt KPanelProbeSettleMs = 19;
const TInt KHwidS68 = 0x24;
const TInt KHwidEl71 = 0x28;

enum TPanelType {
	EPanelL2F50333T,
	EPanelL5F30007T,
	EPanelJbt6k71,
	EPanelPd161971a
};

const TInt KDifBmRegCount = 6;
static const TUint32 KDifBmRegIdentity[KDifBmRegCount] = {
	0x14830820, 0x2D4920E6, 0x460F39AC, 0x5ED55272, 0x779B6B38, 0x000003FE
};
// Output bits 0-7 from input bits 8-15 and back, the same for bits 16-31: the EL71 firmware's frame map
static const TUint32 KDifBmRegPixelByteSwap[KDifBmRegCount] = {
	0x358B2928, 0x0C4101EE, 0x670718A4, 0x7FDD737A, 0x56934A30, 0x000002F6
};

enum TJbtRegister {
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
	EJbtPowerOffLineCount = 0x01E,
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

struct TJbtRegisterValue {
	TUint16 iIndex;
	TUint16 iValue;
};

static const TJbtRegisterValue KJbtInitialState[] = {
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

const TUint KJbtInitialStateCount = sizeof(KJbtInitialState) / sizeof(KJbtInitialState[0]);
const TUint KJbtGammaStateCount = 18;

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

NONSHARABLE_CLASS(DLcdPowerHandler) : public DPowerHandler {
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
	static void WritePanelSetup(TUint aRegisterCount);
	void SwitchPanelOn();
	void SwitchPanelOff();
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
	TBool iPanelOn;
	TBool iWsSwitchOnScreen;
	TBool iBacklightOn;
	TInt iContrast;
	TInt iBrightness;
};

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
	iContrast(KConfigInitialDisplayContrast),
	iBrightness(KConfigInitialDisplayBrightness) {
}

// The panels differ in which lines of the DIF connector are bridged to CS1: the firmware drives CD, D0 and D1
// in turn and reads back CS1
static TBool Cs1FollowsLine(TInt aLine) {
	TBool follows = ETrue;
	for (TInt level = 0; level <= 1; ++level) {
		GPIO_PIN(aLine) = KGpioOutput | (level ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
		NKern::Sleep(NKern::TimerTicks(KPanelProbeSettleMs));
		TBool high = (GPIO_PIN(GPIO_DIF_CS1) & GPIO_DATA) == GPIO_DATA_HIGH;
		follows = follows && high == (level == 1);
	}
	return follows;
}

static TPanelType DetectPanel(TInt aHwid, TInt& aSubvariant) {
	if (aHwid == KHwidS68) {
		aSubvariant = 0;
		return EPanelL2F50333T;
	}

	GPIO_PIN(GPIO_DIF_CS1) = KGpioOutput | GPIO_DATA_LOW;
	GPIO_PIN(GPIO_DIF_CS1) = KGpioInput;
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D1) = KGpioDifAlt | GPIO_PDPU_PULLDOWN;
	TBool followsCd = Cs1FollowsLine(GPIO_DIF_CD);
	GPIO_PIN(GPIO_DIF_CD) = KGpioInput;
	TBool followsD0 = Cs1FollowsLine(GPIO_DIF_D0);
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	TBool followsD1 = Cs1FollowsLine(GPIO_DIF_D1);
	GPIO_PIN(GPIO_DIF_CS1) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_CD) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D1) = KGpioDifAlt;

	if (followsCd) {
		aSubvariant = (followsD0 ? 0 : 2) + (followsD1 ? 0 : 1);
		return aHwid == KHwidEl71 ? EPanelL5F30007T : EPanelPd161971a;
	}
	if (followsD0 && followsD1) {
		aSubvariant = 3;
		return EPanelPd161971a;
	}
	aSubvariant = followsD0 ? 2 : (followsD1 ? 0 : 1);
	return EPanelJbt6k71;
}

TInt DLcdPowerHandler::Create() {
	TInt subvariant;
	TPanelType panel = DetectPanel(static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid, subvariant);
	Kern::Printf("LCD: panel type %d, subvariant %d", panel, subvariant);
	if (panel != EPanelJbt6k71)
		return KErrNotSupported;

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
	InitialiseDif();
	ResetPanel();
	InitialisePanel();
	iFrameDfc.Enque();
}

// The panel keeps showing the last frame: nothing in the BSP tests turns it off yet
void DLcdPowerHandler::PowerDownLcd() {
	iFrameTimer.Cancel();
	iFrameDfc.Cancel();
	if (iFrameInProgress)
		iDmaChannel->CancelAll();
	iFrameInProgress = EFalse;
	SetDifTransfer(DIF_CSREG_CS1 | DIF_CSREG_BSCONF_1x8BIT, KDifTxFifoCfgPio, KDifBmRegIdentity);
	SwitchPanelOff();
}

void DLcdPowerHandler::SendFrame() {
	if (!iDisplayOn || iFrameInProgress)
		return;

	WriteJbtRegister(EJbtHorizontalRamStart, 0x0000);
	WriteJbtRegister(EJbtHorizontalRamEnd, KConfigLcdWidth - 1);
	WriteJbtRegister(EJbtVerticalRamStart, 0x0000);
	WriteJbtRegister(EJbtVerticalRamEnd, KConfigLcdHeight - 1);
	WriteJbtRegister(EJbtRamAddressLow, KJbtFrameStartX);
	WriteJbtRegister(EJbtRamAddressHigh, KJbtFrameStartY);
	WriteJbtCommand(EJbtGramData);

	TDmaTransferConfig src(iVideoRamPhys, KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
	TDmaTransferConfig dst(KHwPhysDifTxd, KDmaPhysAddr, KDmaAddrModeConstant);
	TDmaTransferArgs args(src, dst);
	args.iTransferCount = KConfigLcdFrameSize;
	TInt r = iDmaRequest->Fragment(args);
	if (r != KErrNone) {
		__KTRACE_OPT(KPANIC, Kern::Printf("LCD: DMA fragment failed %d", r));
		return;
	}

	SetDifTransfer(DIF_CSREG_CS1 | DIF_CSREG_BSCONF_4x8BIT, KDifTxFifoCfgDma, KDifBmRegPixelByteSwap);
	DIF_IMSC = DIF_IMSC_TXBREQ;
	DIF_DMAE = DIF_DMAE_TXBREQ;
	Cache::SyncMemoryBeforeDmaWrite(iChunk->LinearAddress(), KConfigLcdFrameSize);
	iFrameInProgress = ETrue;
	iDmaRequest->Queue();
	DIF_ISR = DIF_ISR_TXBREQ;
}

void DLcdPowerHandler::FrameSent(DDmaRequest::TResult aResult) {
	iFrameInProgress = EFalse;
	DIF_DMAE = 0;
	DIF_IMSC = 0;
	SetDifTransfer(DIF_CSREG_CS1 | DIF_CSREG_BSCONF_1x8BIT, KDifTxFifoCfgPio, KDifBmRegIdentity);
	if (aResult != DDmaRequest::EOk) {
		__KTRACE_OPT(KPANIC, Kern::Printf("LCD: frame DMA failed"));
	} else if (!iPanelOn) {
		SwitchPanelOn();
	}
	if (iDisplayOn)
		iFrameTimer.OneShot(NKern::TimerTicks(KFrameIntervalMs), iFrameDfc);
}

void DLcdPowerHandler::WriteGpio(TInt aPin, TUint32 aControl) {
	GPIO_PIN(aPin) = aControl;
}

void DLcdPowerHandler::SetGpioOutput(TInt aPin, TBool aHigh) {
	WriteGpio(aPin, GPIO_PS_MANUAL | GPIO_DIR_OUT | (aHigh ? GPIO_DATA_HIGH : GPIO_DATA_LOW));
}

void DLcdPowerHandler::WaitDifIdle() {
	while (DIF_STAT & DIF_STAT_BSY) {
	}
}

// The DIF takes a new configuration only while it is stopped
void DLcdPowerHandler::SetDifTransfer(TUint32 aCsReg, TUint32 aTxFifoCfg, const TUint32* aBmReg) {
	WaitDifIdle();
	DIF_RUNCTRL = 0;
	DIF_TXFIFO_CFG = aTxFifoCfg;
	DIF_CSREG = aCsReg;
	for (TInt i = 0; i < KDifBmRegCount; ++i)
		(&DIF_BMREG0)[i] = aBmReg[i];
	DIF_RUNCTRL = DIF_RUNCTRL_RUN;
}

void DLcdPowerHandler::WriteDifByte(TBool aCommand, TUint8 aValue) {
	WaitDifIdle();
	DIF_RUNCTRL = 0;
	DIF_CSREG = DIF_CSREG_CS1 | DIF_CSREG_BSCONF_1x8BIT | (aCommand ? DIF_CSREG_CD : 0);
	DIF_RUNCTRL = DIF_RUNCTRL_RUN;
	DIF_TXD = aValue;
	WaitDifIdle();
}

void DLcdPowerHandler::WriteJbtCommand(TUint16 aCommand) {
	WriteDifByte(ETrue, aCommand >> 8);
	WriteDifByte(ETrue, aCommand & 0xFF);
}

void DLcdPowerHandler::WriteJbtRegister(TUint16 aIndex, TUint16 aValue) {
	WriteJbtCommand(aIndex);
	WriteDifByte(EFalse, aValue >> 8);
	WriteDifByte(EFalse, aValue & 0xFF);
}

void DLcdPowerHandler::InitialiseDif() {
	GPIO_CLC = KModClcRmc1;
	WriteGpio(GPIO_DIF_CD, KGpioDifControl);
	WriteGpio(GPIO_DIF_CS1, KGpioDifControl);
	WriteGpio(GPIO_DIF_WR, KGpioDifControl);
	WriteGpio(GPIO_DIF_RD, KGpioDifControl);
	WriteGpio(GPIO_DIF_D0, GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT);
	WriteGpio(GPIO_DIF_D1, KGpioDifData);
	WriteGpio(GPIO_DIF_D2, KGpioDifData);
	WriteGpio(GPIO_DIF_D3, KGpioDifData);
	WriteGpio(GPIO_DIF_D4, KGpioDifData);
	WriteGpio(GPIO_DIF_D5, KGpioDifData);
	WriteGpio(GPIO_DIF_D6, KGpioDifData);
	WriteGpio(GPIO_DIF_D7, KGpioDifData);
	WriteGpio(GPIO_DIF_VD, GPIO_PS_MANUAL);
	SetGpioOutput(GPIO_DIF_RESET1, EFalse);

	DIF_CLC = KModClcRmc1;
	DIF_RUNCTRL = 0;
	DIF_CON = 0;
	DIF_PERREG = DIF_PERREG_DIFPERMODE_PARALLEL;
	DIF_LCDTIM1 = KDifLcdTim1Write;
	DIF_LCDTIM2 = KDifLcdTim2Write;
	SetDifTransfer(DIF_CSREG_CS1 | DIF_CSREG_CD | DIF_CSREG_BSCONF_1x8BIT, KDifTxFifoCfgPio, KDifBmRegIdentity);
}

void DLcdPowerHandler::ResetPanel() {
	SetGpioOutput(GPIO_DIF_RESET1, EFalse);
	NKern::Sleep(NKern::TimerTicks(10));
	SetGpioOutput(GPIO_DIF_RESET1, ETrue);
	NKern::Sleep(NKern::TimerTicks(120));
}

// Four zero data bytes with CD low and RD high, both driven by hand, synchronise the 8-bit interface
void DLcdPowerHandler::SyncParallelInterface() {
	SetGpioOutput(GPIO_DIF_CD, EFalse);
	SetGpioOutput(GPIO_DIF_RD, ETrue);
	for (TInt i = 0; i < 4; ++i)
		WriteDifByte(EFalse, 0);
	SetGpioOutput(GPIO_DIF_CD, ETrue);
	SetGpioOutput(GPIO_DIF_RD, EFalse);
	WriteGpio(GPIO_DIF_CD, KGpioDifControl);
	WriteGpio(GPIO_DIF_RD, GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT);
}

void DLcdPowerHandler::WritePanelSetup(TUint aRegisterCount) {
	WriteJbtRegister(0x05FF, 0x0000);
	SyncParallelInterface();
	WriteJbtRegister(EJbtMode, 0x0005);
	NKern::Sleep(NKern::TimerTicks(1));
	for (TUint i = 0; i < aRegisterCount; ++i)
		WriteJbtRegister(KJbtInitialState[i].iIndex, KJbtInitialState[i].iValue);
}

void DLcdPowerHandler::InitialisePanel() {
	for (TInt i = 0; i < 3; ++i) {
		WriteJbtCommand(EJbtOscillation);
		NKern::Sleep(NKern::TimerTicks(1));
	}
	WritePanelSetup(KJbtInitialStateCount);
	WriteJbtRegister(EJbtDisplayControl, 0xC010);
	NKern::Sleep(NKern::TimerTicks(30));
	WriteJbtRegister(EJbtAutoManagementControl, 0x0001);
}

// The panel shows a picture only once the first frame is in its memory
void DLcdPowerHandler::SwitchPanelOn() {
	WritePanelSetup(KJbtGammaStateCount);
	WriteJbtRegister(EJbtDisplayControl, 0xF7FE);
	iPanelOn = ETrue;
}

void DLcdPowerHandler::SwitchPanelOff() {
	static const TJbtRegisterValue KJbtRestoreState[] = {
		{EJbtPowerSupplyControl1, 0x00F6},
		{EJbtFrFrequencyAdjustment, 0x0011},
		{EJbtLcdDrivingSignal, 0x0200},
		{EJbtEntryMode, 0x0120},
		{EJbtDisplayMode1, 0x4004},
		{EJbtAmplifierCapability, 0x0000},
	};
	static const TJbtRegisterValue KJbtFullWindow[] = {
		{EJbtScreen1DriveStart, 0x0000},
		{EJbtScreen1DriveEnd, 0x013F},
		{EJbtHorizontalRamStart, 0x0000},
		{EJbtHorizontalRamEnd, 0x00EF},
		{EJbtVerticalRamStart, 0x0000},
		{EJbtVerticalRamEnd, 0x013F},
		{EJbtRamAddressLow, KJbtFrameStartX},
		{EJbtRamAddressHigh, KJbtFrameStartY},
	};
	static const TUint16 KJbtPowerOffSteps[] = {0xF7EE, 0xF012, 0xE011, 0xC011};

	for (TUint i = 0; i < sizeof(KJbtRestoreState) / sizeof(KJbtRestoreState[0]); ++i)
		WriteJbtRegister(KJbtRestoreState[i].iIndex, KJbtRestoreState[i].iValue);
	NKern::Sleep(NKern::TimerTicks(1));
	for (TUint i = 0; i < sizeof(KJbtFullWindow) / sizeof(KJbtFullWindow[0]); ++i)
		WriteJbtRegister(KJbtFullWindow[i].iIndex, KJbtFullWindow[i].iValue);
	WriteJbtRegister(EJbtPowerOffLineCount, 0x000A);
	for (TUint i = 0; i < sizeof(KJbtPowerOffSteps) / sizeof(KJbtPowerOffSteps[0]); ++i) {
		WriteJbtRegister(EJbtDisplayControl, KJbtPowerOffSteps[i]);
		NKern::Sleep(NKern::TimerTicks(50));
	}
	WriteJbtRegister(EJbtDisplayControl, 0x4010);
	NKern::Sleep(NKern::TimerTicks(25));
	WriteJbtRegister(EJbtDisplayControl, 0x0010);
	NKern::Sleep(NKern::TimerTicks(5));
	SetGpioOutput(GPIO_DIF_RESET1, EFalse);
	iPanelOn = EFalse;
}

void DLcdPowerHandler::SplashScreen() {
	static const TUint16 KBars[] = {
		0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000
	};
	const TInt KBarCount = sizeof(KBars) / sizeof(KBars[0]);
	const TInt KBarsHeight = KConfigLcdHeight * 3 / 4;

	TUint8* line = reinterpret_cast<TUint8*>(iVideoInfo.iVideoAddress + iVideoInfo.iOffsetToFirstPixel);
	for (TInt y = 0; y < KConfigLcdHeight; ++y) {
		TUint16* pixel = reinterpret_cast<TUint16*>(line);
		for (TInt x = 0; x < KConfigLcdWidth; ++x) {
			if (y < KBarsHeight) {
				pixel[x] = KBars[x * KBarCount / KConfigLcdWidth];
			} else {
				TUint grey = x * 32 / KConfigLcdWidth;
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
	return KErrNone;
}

void DLcdPowerHandler::ScreenInfo(TScreenInfoV01& aInfo) {
	aInfo.iWindowHandleValid = EFalse;
	aInfo.iWindowHandle = NULL;
	aInfo.iScreenAddressValid = ETrue;
	aInfo.iScreenAddress = reinterpret_cast<TAny*>(iChunk->LinearAddress());
	aInfo.iScreenSize.iWidth = KConfigLcdWidth;
	aInfo.iScreenSize.iHeight = KConfigLcdHeight;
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

DECLARE_STANDARD_EXTENSION() {
	__KTRACE_OPT(KPOWER, Kern::Printf("Starting LCD power manager"));
	DLcdPowerHandler* handler = new DLcdPowerHandler;
	if (handler == NULL)
		return KErrNoMemory;
	return handler->Create();
}
