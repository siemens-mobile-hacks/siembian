#include <drivers/mmccd_ifc.h>
#include <drivers/sdcard.h>
#include <drivers/dma.h>
#include <kernel/kern_priv.h>
#include <kernel/cache.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>
#include <pmb8876_dma.h>
#include <pmb8876_clock.h>
#include <pmb8876_mci.h>

// PMB8876 MMCI_CLC.RMC=1 divides the selected source by eight (BSP unit/mmci/clock.c).
const TUint KMciMclkDivider = 8;
const TUint KMciIdentificationKhz = 400;
const TUint32 KMciDataTimeoutCycles = 0x00FFFFFF;
const TInt KMciPowerRampMs = 10;
const TInt KMciInitialisationClocksUs = 1000;
const TInt KMciWriteGapUs = 10;
const TInt KMciBufferSize = 64 * 1024;
const TInt KMciDmaDesCount = 4;
const TUint8 KMciDmaDfcPriority = 2;
const TInt KMciCompletionDfcPriority = 1;
const TUint32 KMciAllClear = MCI_CLEAR_CMDCRCFAILCLR | MCI_CLEAR_DATACRCFAILCLR | MCI_CLEAR_CMDTIMEOUTCLR |
	MCI_CLEAR_DATATIMEOUTCLR | MCI_CLEAR_TXUNDERRUNCLR | MCI_CLEAR_RXOVERRUNCLR | MCI_CLEAR_CMDRESPENDCLR |
	MCI_CLEAR_CMDSENTCLR | MCI_CLEAR_DATAENDCLR | MCI_CLEAR_STARTBITERRCLR | MCI_CLEAR_DATABLOCKENDCLR;
const TUint32 KMciCommandDone = MCI_STATUS_CMDCRCFAIL | MCI_STATUS_CMDTIMEOUT | MCI_STATUS_CMDRESPEND |
	MCI_STATUS_CMDSENT;
const TUint32 KMciDataErrors = MCI_STATUS_DATACRCFAIL | MCI_STATUS_DATATIMEOUT | MCI_STATUS_TXUNDERRUN |
	MCI_STATUS_RXOVERRUN | MCI_STATUS_STARTBITERR;
// The card supplies 2.8 V to 3.0 V
const TUint KMciOcrWindow = KBit16 | KBit17;
const TInt KMciMaxCurrentUa = 100000;
const TInt KMciInactivitySeconds = 5;
const TInt KMciNotLockedSeconds = 5;
_LIT(KMciDeviceName, "SDCard0");
static const TInt KMciDriveNumbers[] = {1};

class DPmb8876MciStack : public DSDStack {
public:
	DPmb8876MciStack(TInt aBus, DMMCSocket* aSocket);
	virtual TInt Init();
private:
	virtual void MachineInfo(TMMCMachineInfo& aMachineInfo);
	virtual void MachineInfo(TDes8& aMachineInfo);
	virtual void GetBufferInfo(TUint8** aMDBuf, TInt* aMDBufLen);
	virtual void SetBusConfigDefaults(TMMCBusConfig& aConfig, TUint aClock);
	virtual void InitClockOff();
	virtual void ASSPReset();
	virtual void ASSPDisengage();
	virtual void DoPowerDown();
	virtual TMMCErr DoPowerUpSM();
	virtual TMMCErr InitClockOnSM();
	virtual TMMCErr IssueMMCCommandSM();
	virtual TInt ProgramPeriodInMilliSeconds() const;
	virtual void AdjustPartialRead(const TMMCard* aCard, TUint32 aStart, TUint32 aEnd, TUint32* aPhysStart,
		TUint32* aPhysEnd) const;
	virtual void AddressCard(TInt aCardNumber);
	virtual TMMCErr DoWakeUpSM();
private:
	static void Isr(TAny* aPtr);
	static void CompletionDfc(TAny* aPtr);
	void HandleCommandEnd(TUint32 aStatus);
	void HandleData(TUint32 aStatus);
	void StartDataInterrupts();
	TInt OpenDma(TPmb8876DmaChannel aCookie, TDmaChannel*& aChannel, DDmaRequest*& aRequest);
	TBool QueueDma(TMMCCommandDesc& aCmd);
	static void DmaDone(DDmaRequest::TResult aResult, TAny* aPtr);
	void Complete(TUint32 aBlockedOn, TMMCErr aErr);
	TInt SetCardClock(TUint aKhz);
	TBool StartPowerDelay();
	void StopHardware();
private:
	DPlatChunkHw* iBufferChunk;
	TPhysAddr iBufferPhys;
	TUint8* iBuffer;
	TDmaChannel* iRxDma;
	TDmaChannel* iTxDma;
	DDmaRequest* iRxRequest;
	DDmaRequest* iTxRequest;
	TBool iInData;
	TBool iRead;
	TBool iWrite;
	TBool iNoCrc;
	RPmb8876Clock iClock;
	NTimer iPowerTimer;
	TDfc iCompletionDfc;
	TUint32 iBlockedOn;
	TMMCErr iCompletionErr;
};

class DPmb8876MciPsu : public DMMCPsu {
public:
	DPmb8876MciPsu(TInt aPsuNum, TInt aMediaChangeNum);
private:
	virtual void DoSetState(TPBusPsuState aState);
	virtual void DoCheckVoltage();
	virtual void PsuInfo(TPBusPsuInfo& aInfo);
};

class TPmb8876MciController : public TMMCardControllerInterface {
private:
	virtual TInt Init();
	virtual TBool IsMMCSocket(TInt aSocket, SMediaDeviceInfo& aMediaDeviceInfo);
	virtual DMMCSocket* NewSocket(TInt aSocketNum, TMMCPasswordStore* aPasswordStore);
	virtual DMMCStack* NewStack(TInt aSocketNum, DMMCSocket* aSocket);
	virtual DMMCMediaChange* NewMediaChange(TInt aMcId);
	virtual DMMCPsu* NewVcc(TInt aVccNum, TInt aMcId);
	virtual TInt MediaChangeID(TInt aSocket);
	virtual TInt VccID(TInt aSocket);
};

// The PL180 needs three MCLK and two PCLK cycles between writes of COMMAND or DATACTRL
static void WaitWriteGap() {
	Kern::NanoWait(KMciWriteGapUs * 1000);
}

DPmb8876MciStack::DPmb8876MciStack(TInt aBus, DMMCSocket* aSocket)
	: DSDStack(aBus, aSocket),
	iCompletionDfc(CompletionDfc, this, KMciCompletionDfcPriority) {
}

TInt DPmb8876MciStack::Init() {
	iCardArray = new TSDCardArray(this);
	if (iCardArray == NULL)
		return KErrNoMemory;
	TInt r = iClock.Open(EClkMmc);
	if (r != KErrNone)
		return r;
	MMCI_CLC = 1 << MOD_CLC_RMC_SHIFT;
	r = Epoc::AllocPhysicalRam(KMciBufferSize, iBufferPhys);
	if (r != KErrNone)
		return r;
	r = DPlatChunkHw::New(iBufferChunk, iBufferPhys, KMciBufferSize, EMapAttrSupRw | EMapAttrFullyBlocking);
	if (r != KErrNone)
		return r;
	iBuffer = reinterpret_cast<TUint8*>(iBufferChunk->LinearAddress());
	r = OpenDma(EDmaChannelMciRx, iRxDma, iRxRequest);
	if (r == KErrNone)
		r = OpenDma(EDmaChannelMciTx, iTxDma, iTxRequest);
	if (r != KErrNone)
		return r;
	iCompletionDfc.SetDfcQ(MMCSocket()->DfcQ());
	r = Interrupt::Bind(VIC_MCI_INTR0_IRQ, Isr, this);
	if (r != KErrNone)
		return r;
	Interrupt::Enable(VIC_MCI_INTR0_IRQ);
	return DSDStack::Init();
}

TInt DPmb8876MciStack::OpenDma(TPmb8876DmaChannel aCookie, TDmaChannel*& aChannel, DDmaRequest*& aRequest) {
	TDmaChannel::SCreateInfo info;
	info.iCookie = aCookie;
	info.iDesCount = KMciDmaDesCount;
	info.iDfcQ = MMCSocket()->DfcQ();
	info.iDfcPriority = KMciDmaDfcPriority;
	TInt r = TDmaChannel::Open(info, aChannel);
	if (r != KErrNone)
		return r;
	aRequest = new DDmaRequest(*aChannel, DmaDone, this);
	return aRequest != NULL ? KErrNone : KErrNoMemory;
}

// The MCI ends a transfer with DATAEND once the DMAC has moved the last word
void DPmb8876MciStack::DmaDone(DDmaRequest::TResult /*aResult*/, TAny* /*aPtr*/) {
}

// The PL180 is the flow controller, so the data must be one contiguous run: the stack's own buffer, or a
// physical address the media driver gives
TBool DPmb8876MciStack::QueueDma(TMMCCommandDesc& aCmd) {
	TPhysAddr memory;
	if (aCmd.IsPhysicalAddress()) {
		memory = reinterpret_cast<TPhysAddr>(aCmd.iDataMemoryP);
	} else if (aCmd.iDataMemoryP >= iBuffer && aCmd.iDataMemoryP + aCmd.iTotalLength <= iBuffer + KMciBufferSize) {
		memory = iBufferPhys + (aCmd.iDataMemoryP - iBuffer);
	} else {
		return EFalse;
	}
	TDmaTransferConfig memoryConfig(memory, KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
	TDmaTransferConfig fifoConfig(KHwPhysMciFifo, KDmaPhysAddr, KDmaAddrModeConstant);
	DDmaRequest& request = iWrite ? *iTxRequest : *iRxRequest;
	TDmaTransferArgs args = iWrite ? TDmaTransferArgs(memoryConfig, fifoConfig) : TDmaTransferArgs(fifoConfig, memoryConfig);
	args.iTransferCount = aCmd.iTotalLength;
	if (request.Fragment(args) != KErrNone)
		return EFalse;
	request.Queue();
	return ETrue;
}

void DPmb8876MciStack::MachineInfo(TMMCMachineInfo& aMachineInfo) {
	aMachineInfo.iTotalSockets = 1;
	aMachineInfo.iTotalMediaChanges = 1;
	aMachineInfo.iTotalPrimarySupplies = 1;
	aMachineInfo.iSPIMode = EFalse;
	aMachineInfo.iBaseBusNumber = 0;
	aMachineInfo.iFlags = TMMCMachineInfo::ESupportsR7 | KMciBoardFlags;
}

void DPmb8876MciStack::MachineInfo(TDes8& aMachineInfo) {
	TMMCMachineInfoV44& info = static_cast<TMMCMachineInfoV44Pckg&>(aMachineInfo)();
	MachineInfo(info);
	info.iVersion = TMMCMachineInfoV4::EVersion4;
	info.iMaxBusWidth = EBusWidth1;
}

void DPmb8876MciStack::GetBufferInfo(TUint8** aMDBuf, TInt* aMDBufLen) {
	*aMDBuf = iBuffer;
	*aMDBufLen = KMciBufferSize;
}

void DPmb8876MciStack::SetBusConfigDefaults(TMMCBusConfig& aConfig, TUint aClock) {
	aConfig.iBusClock = aClock;
	aConfig.iClockIn = 0;
	aConfig.iClockOut = 0;
	aConfig.iResponseTimeOut = 64;
	aConfig.iDataTimeOut = KMciDataTimeoutCycles;
	aConfig.iBusyTimeOut = 1000000;
}

// The card clock is MCLK / (2 * (CLKDIV + 1)), never above what was asked for
TInt DPmb8876MciStack::SetCardClock(TUint aKhz) {
	TInt r = iClock.Enable();
	if (r != KErrNone)
		return r;
	TUint inputHz;
	r = iClock.Rate(inputHz);
	if (r != KErrNone) {
		iClock.Disable();
		return r;
	}
	TUint mclkKhz = inputHz / (KMciMclkDivider * 1000);
	TUint clkdiv = aKhz == 0 ? 0xFF : (mclkKhz + 2 * aKhz - 1) / (2 * aKhz) - 1;
	if (clkdiv > 0xFF)
		clkdiv = 0xFF;
	MCI_CLOCK = MCI_CLOCK_ENABLE | (clkdiv << MCI_CLOCK_CLKDIV_SHIFT);
	WaitWriteGap();
	return KErrNone;
}

void DPmb8876MciStack::InitClockOff() {
}

void DPmb8876MciStack::StopHardware() {
	MCI_MASK0 = 0;
	iPowerTimer.Cancel();
	iCompletionDfc.Cancel();
	MCI_COMMAND = 0;
	MCI_DATACTRL = 0;
	MCI_CLEAR = KMciAllClear;
	iInData = EFalse;
	iRxDma->CancelAll();
	iTxDma->CancelAll();
	iClock.Disable();
}

// The stack also disengages after it has dropped the session, and then clears its state itself
void DPmb8876MciStack::ASSPDisengage() {
	StopHardware();
	if (iSessionP != NULL)
		ReportASSPDisengaged();
}

void DPmb8876MciStack::ASSPReset() {
	MCI_CLOCK = 0;
	ASSPDisengage();
}

void DPmb8876MciStack::DoPowerDown() {
	ASSPReset();
	MCI_POWER = MCI_POWER_CTRL_POWER_OFF;
}

TBool DPmb8876MciStack::StartPowerDelay() {
	iBlockedOn = KMMCBlockOnASSPFunction;
	iCompletionErr = KMMCErrNone;
	if (iPowerTimer.OneShot(NKern::TimerTicks(KMciPowerRampMs), iCompletionDfc) != KErrNone) {
		DoPowerDown();
		MMCSocket()->iVcc->SetState(EPsuOff);
		return EFalse;
	}
	BlockCurrentSession(KMMCBlockOnASSPFunction);
	return ETrue;
}

// The card clock and the command and data lines start once the card supply is on; CMD and DAT0 need their
// pull-ups or block reads fail with DATACRCFAIL (pmb887x-emu bsp/unit/mmci/sdcard.c)
TMMCErr DPmb8876MciStack::DoPowerUpSM() {
	enum TStates {
		EStBegin,
		EStSupplyReady,
		EStControllerReady,
		EStEnd
	};
	SMF_BEGIN
		MCI_SELECT = MCI_SELECT_SDCARD;
		StopHardware();
		MCI_POWER = MCI_POWER_CTRL_POWER_OFF;
		if (MMCSocket()->iVcc->SetState(EPsuOnCurLimit) != KErrNone) {
			MMCSocket()->iVcc->SetState(EPsuOff);
			SMF_RETURN(KMMCErrHardware)
		}
		ReportASSPEngaged();
		if (!StartPowerDelay())
			SMF_RETURN(KMMCErrHardware)
		SMF_WAITS(EStSupplyReady)

	SMF_STATE(EStSupplyReady)
		GPIO_PIN(GPIO_MMCI_CLK) = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT;
		GPIO_PIN(GPIO_MMCI_CMD) = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_PDPU_PULLUP;
		GPIO_PIN(GPIO_MMCI_DAT0) = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_PDPU_PULLUP;
		MCI_POWER = MCI_POWER_CTRL_POWER_UP;
		if (!StartPowerDelay())
			SMF_RETURN(KMMCErrHardware)
		SMF_WAITS(EStControllerReady)

	SMF_STATE(EStControllerReady)
		MCI_POWER = MCI_POWER_CTRL_POWER_ON;
		WaitWriteGap();
		ReportPowerUp();
	SMF_END
}

TMMCErr DPmb8876MciStack::InitClockOnSM() {
	enum TStates {
		EStBegin,
		EStEnd
	};
	SMF_BEGIN
		if (SetCardClock(KMciIdentificationKhz) != KErrNone)
			SMF_RETURN(KMMCErrGeneral)
		ReportASSPEngaged();
		Kern::NanoWait(KMciInitialisationClocksUs * 1000);
		iClock.Disable();
	SMF_END
}

TMMCErr DPmb8876MciStack::DoWakeUpSM() {
	enum TStates {
		EStBegin,
		EStEnd
	};
	SMF_BEGIN
	SMF_END
}

// A read enables the data path before the command; a write only after its response, as the PL180 requires
TMMCErr DPmb8876MciStack::IssueMMCCommandSM() {
	enum TStates {
		EStBegin,
		EStResponse,
		EStDataDone,
		EStStopped,
		EStEnd
	};
	TMMCCommandDesc& cmd = Command();
	SMF_BEGIN
		if (SetCardClock(BusConfig().iBusClock) != KErrNone)
			SMF_RETURN(KMMCErrGeneral)
		TBool hasData = cmd.iSpec.iCommandType == ECmdTypeADTCS && cmd.iTotalLength > 0;
		TUint32 command = cmd.iCommand | MCI_COMMAND_ENABLE;
		switch (cmd.iSpec.iResponseType) {
			case ERespTypeNone:
				break;
			case ERespTypeR2:
				command |= MCI_COMMAND_RESPONSE | MCI_COMMAND_LONGRSP;
				break;
			default:
				command |= MCI_COMMAND_RESPONSE;
				break;
		}
		iNoCrc = cmd.iSpec.iResponseType == ERespTypeR3 || cmd.iSpec.iResponseType == ERespTypeR4;
		iInData = EFalse;
		iWrite = hasData && cmd.iSpec.iDirection == EDirWrite;
		iRead = hasData && !iWrite;

		MCI_CLEAR = KMciAllClear;
		if (hasData) {
			if (!QueueDma(cmd)) {
				iClock.Disable();
				SMF_RETURN(KMMCErrNotSupported)
			}
			TUint blockSizeLog2 = __e32_find_ms1_32(cmd.iBlockLength);
			MCI_DATATIMER = KMciDataTimeoutCycles;
			MCI_DATALENGTH = cmd.iTotalLength;
			if (iRead) {
				MCI_DATACTRL = MCI_DATACTRL_ENABLE | MCI_DATACTRL_DIRECTION_READ | MCI_DATACTRL_MODE_BLOCK |
					MCI_DATACTRL_DMAENABLE | (blockSizeLog2 << MCI_DATACTRL_BLOCKSIZE_SHIFT);
				WaitWriteGap();
			}
		}
		MCI_MASK0 = cmd.iSpec.iResponseType == ERespTypeNone ? MCI_MASK0_CMDSENT :
			(MCI_MASK0_CMDCRCFAIL | MCI_MASK0_CMDTIMEOUT | MCI_MASK0_CMDRESPEND);
		MCI_ARGUMENT = cmd.iArgument;
		BlockCurrentSession(KMMCBlockOnASSPFunction);
		MCI_COMMAND = command;
		SMF_WAITS(EStResponse)

	SMF_STATE(EStResponse)
		MCI_COMMAND = 0;
		if (err != KMMCErrNone || iRead)
			MCI_DATACTRL = 0;
		if (err != KMMCErrNone) {
			iClock.Disable();
			SMF_RETURN(err)
		}
		if (cmd.iSpec.iResponseType == ERespTypeR2) {
			TUint8* response = Session().ResponseP();
			TMMC::BigEndian4Bytes(response, MCI_RESPONSE0);
			TMMC::BigEndian4Bytes(response + 4, MCI_RESPONSE1);
			TMMC::BigEndian4Bytes(response + 8, MCI_RESPONSE2);
			TMMC::BigEndian4Bytes(response + 12, MCI_RESPONSE3);
		} else if (cmd.iSpec.iResponseType != ERespTypeNone) {
			TMMC::BigEndian4Bytes(Session().ResponseP(), MCI_RESPONSE0);
		}
		if (iRead) {
			cmd.iBytesDone += cmd.iTotalLength;
			SMF_GOTOS(EStDataDone)
		}
		if (!iWrite) {
			iClock.Disable();
			SMF_RETURN(KMMCErrNone)
		}

		TUint blockSizeLog2 = __e32_find_ms1_32(cmd.iBlockLength);
		MCI_DATACTRL = MCI_DATACTRL_ENABLE | MCI_DATACTRL_DIRECTION_WRITE | MCI_DATACTRL_MODE_BLOCK |
			MCI_DATACTRL_DMAENABLE | (blockSizeLog2 << MCI_DATACTRL_BLOCKSIZE_SHIFT);
		WaitWriteGap();
		BlockCurrentSession(KMMCBlockOnDataTransfer);
		StartDataInterrupts();
		SMF_WAITS(EStDataDone)

	SMF_STATE(EStDataDone)
		MCI_DATACTRL = 0;
		if (err != KMMCErrNone) {
			iClock.Disable();
			SMF_RETURN(err)
		}
		if (iWrite)
			cmd.iBytesDone += cmd.iTotalLength;
		if (!cmd.iSpec.iUseStopTransmission) {
			iClock.Disable();
			SMF_RETURN(KMMCErrNone)
		}
		iRead = EFalse;
		iWrite = EFalse;
		iNoCrc = EFalse;
		MCI_CLEAR = KMciAllClear;
		MCI_MASK0 = MCI_MASK0_CMDCRCFAIL | MCI_MASK0_CMDTIMEOUT | MCI_MASK0_CMDRESPEND;
		MCI_ARGUMENT = 0;
		BlockCurrentSession(KMMCBlockOnASSPFunction);
		MCI_COMMAND = ECmdStopTransmission | MCI_COMMAND_RESPONSE | MCI_COMMAND_ENABLE;
		SMF_WAITS(EStStopped)

	SMF_STATE(EStStopped)
		MCI_COMMAND = 0;
		iClock.Disable();
		SMF_RETURN(err)
	SMF_END
}

// R3 and R4 carry no CRC, so the PL180 reports CMDCRCFAIL for them
void DPmb8876MciStack::HandleCommandEnd(TUint32 aStatus) {
	MCI_MASK0 = 0;
	TMMCErr err = KMMCErrNone;
	if (aStatus & MCI_STATUS_CMDTIMEOUT)
		err = KMMCErrResponseTimeOut;
	else if ((aStatus & MCI_STATUS_CMDCRCFAIL) && !iNoCrc)
		err = KMMCErrResponseCRC;
	MCI_CLEAR = MCI_CLEAR_CMDCRCFAILCLR | MCI_CLEAR_CMDTIMEOUTCLR | MCI_CLEAR_CMDRESPENDCLR | MCI_CLEAR_CMDSENTCLR;
	if (err == KMMCErrNone && iRead)
		StartDataInterrupts();
	else
		Complete(KMMCBlockOnASSPFunction, err);
}

void DPmb8876MciStack::HandleData(TUint32 aStatus) {
	TMMCErr err = KMMCErrNone;
	if (aStatus & MCI_STATUS_DATACRCFAIL)
		err = KMMCErrDataCRC;
	else if (aStatus & (MCI_STATUS_DATATIMEOUT | MCI_STATUS_STARTBITERR))
		err = KMMCErrDataTimeOut;
	else if (aStatus & (MCI_STATUS_TXUNDERRUN | MCI_STATUS_RXOVERRUN))
		err = KMMCErrGeneral;
	else if ((aStatus & MCI_STATUS_DATAEND) == 0)
		return;

	MCI_MASK0 = 0;
	MCI_CLEAR = KMciAllClear;
	iInData = EFalse;
	Complete(iRead ? KMMCBlockOnASSPFunction : KMMCBlockOnDataTransfer, err);
}

void DPmb8876MciStack::StartDataInterrupts() {
	iInData = ETrue;
	MCI_MASK0 = MCI_MASK0_DATAEND | MCI_MASK0_DATACRCFAIL | MCI_MASK0_DATATIMEOUT | MCI_MASK0_TXUNDERRUN |
		MCI_MASK0_RXOVERRUN | MCI_MASK0_STARTBITERR;
}

// The stack may only be unblocked from its own thread, not from the interrupt
void DPmb8876MciStack::Complete(TUint32 aBlockedOn, TMMCErr aErr) {
	iBlockedOn = aBlockedOn;
	iCompletionErr = aErr;
	iCompletionDfc.Add();
}

void DPmb8876MciStack::CompletionDfc(TAny* aPtr) {
	DPmb8876MciStack& me = *static_cast<DPmb8876MciStack*>(aPtr);
	me.UnBlockCurrentSession(me.iBlockedOn, me.iCompletionErr);
}

void DPmb8876MciStack::Isr(TAny* aPtr) {
	DPmb8876MciStack& me = *static_cast<DPmb8876MciStack*>(aPtr);
	TUint32 status = MCI_STATUS & MCI_MASK0;
	if (me.iInData)
		me.HandleData(status | (MCI_STATUS & (KMciDataErrors | MCI_STATUS_DATAEND)));
	else if (status & KMciCommandDone)
		me.HandleCommandEnd(status);
}

TInt DPmb8876MciStack::ProgramPeriodInMilliSeconds() const {
	return 4;
}

void DPmb8876MciStack::AdjustPartialRead(const TMMCard* /*aCard*/, TUint32 aStart, TUint32 aEnd,
		TUint32* aPhysStart, TUint32* aPhysEnd) const {
	const TUint32 KBlockMask = KMMCardHighCapBlockSize - 1;
	*aPhysStart = aStart & ~KBlockMask;
	*aPhysEnd = (aEnd + KBlockMask) & ~KBlockMask;
}

void DPmb8876MciStack::AddressCard(TInt /*aCardNumber*/) {
}

DPmb8876MciPsu::DPmb8876MciPsu(TInt aPsuNum, TInt aMediaChangeNum)
	: DMMCPsu(aPsuNum, aMediaChangeNum) {
}

void DPmb8876MciPsu::DoSetState(TPBusPsuState aState) {
	MciBoardSetPower(aState != EPsuOff);
}

void DPmb8876MciPsu::DoCheckVoltage() {
	ReceiveVoltageCheckResult(KErrNone);
}

void DPmb8876MciPsu::PsuInfo(TPBusPsuInfo& aInfo) {
	aInfo.iVoltageSupported = KMciOcrWindow;
	aInfo.iMaxCurrentInMicroAmps = KMciMaxCurrentUa;
	aInfo.iVoltCheckInterval = 0;
	aInfo.iVoltCheckMethod = EPsuChkComparator;
	aInfo.iNotLockedTimeOut = KMciNotLockedSeconds;
	aInfo.iInactivityTimeOut = KMciInactivitySeconds;
}

TInt TPmb8876MciController::Init() {
	return KErrNone;
}

TBool TPmb8876MciController::IsMMCSocket(TInt aSocket, SMediaDeviceInfo& aMediaDeviceInfo) {
	if (aSocket != 0)
		return EFalse;
	aMediaDeviceInfo.iDevice = MEDIA_DEVICE_MMC;
	aMediaDeviceInfo.iDriveCount = sizeof(KMciDriveNumbers) / sizeof(KMciDriveNumbers[0]);
	aMediaDeviceInfo.iDriveList = KMciDriveNumbers;
	aMediaDeviceInfo.iNumMedia = 1;
	aMediaDeviceInfo.iDeviceName = &KMciDeviceName;
	return ETrue;
}

DMMCSocket* TPmb8876MciController::NewSocket(TInt aSocketNum, TMMCPasswordStore* aPasswordStore) {
	return new DMMCSocket(aSocketNum, aPasswordStore);
}

DMMCStack* TPmb8876MciController::NewStack(TInt aSocketNum, DMMCSocket* aSocket) {
	return new DPmb8876MciStack(aSocketNum, aSocket);
}

DMMCMediaChange* TPmb8876MciController::NewMediaChange(TInt aMcId) {
	return MciBoardNewMediaChange(aMcId);
}

DMMCPsu* TPmb8876MciController::NewVcc(TInt aVccNum, TInt aMcId) {
	return new DPmb8876MciPsu(aVccNum, aMcId);
}

TInt TPmb8876MciController::MediaChangeID(TInt /*aSocket*/) {
	return 0;
}

TInt TPmb8876MciController::VccID(TInt /*aSocket*/) {
	return 0;
}

DECLARE_STANDARD_EXTENSION() {
	TPmb8876MciController* controller = new TPmb8876MciController;
	if (controller == NULL)
		return KErrNoMemory;
	return controller->Create();
}
