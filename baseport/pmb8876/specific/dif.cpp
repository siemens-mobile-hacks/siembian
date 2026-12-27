#include <kernel/kernel.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>
#include <pmb8876_dif.h>

const TUint32 KModClcRmc1 = 1 << MOD_CLC_RMC_SHIFT;

const TUint32 KGpioDifControl = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_DATA_HIGH;
const TUint32 KGpioDifData = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_PDPU_PULLDOWN;
const TUint32 KGpioDifAlt = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PS_ALT;
const TUint32 KGpioOutput = GPIO_PS_MANUAL | GPIO_DIR_OUT;

const TUint32 KDifTxFifoCfgPio = DIF_TXFIFO_CFG_TXBS_8_WORD | DIF_TXFIFO_CFG_TXFA_4 | DIF_TXFIFO_CFG_TXFC;
const TUint32 KDifTxFifoCfgDma = DIF_TXFIFO_CFG_TXBS_8_WORD | DIF_TXFIFO_CFG_TXFA_4;

const TInt KDifTimeoutMs = 10;
const TInt KDifBmRegCount = 6;
static const TUint32 KDifBmRegIdentity[KDifBmRegCount] = {
	0x14830820, 0x2D4920E6, 0x460F39AC, 0x5ED55272, 0x779B6B38, 0x000003FE
};
// Output bits 0-7 from input bits 8-15 and back, the same for bits 16-31: the bytes of each 16-bit pixel swapped
static const TUint32 KDifBmRegPixelByteSwap[KDifBmRegCount] = {
	0x358B2928, 0x0C4101EE, 0x670718A4, 0x7FDD737A, 0x56934A30, 0x000002F6
};

static void SetPinOutput(TInt aPin, TBool aHigh) {
	GPIO_PIN(aPin) = KGpioOutput | (aHigh ? GPIO_DATA_HIGH : GPIO_DATA_LOW);
}

static TBool WaitDifIdle() {
	if (!(DIF_STAT & DIF_STAT_BSY))
		return ETrue;
	TUint32 start = NKern::TickCount();
	TUint32 timeout = NKern::TimerTicks(KDifTimeoutMs);
	while (DIF_STAT & DIF_STAT_BSY) {
		if (NKern::TickCount() - start >= timeout)
			return EFalse;
	}
	return ETrue;
}

// The DIF takes a new configuration only while it is stopped
static void SetDifTransfer(TUint32 aCsReg, TUint32 aTxFifoCfg, const TUint32* aBmReg) {
	DIF_RUNCTRL = 0;
	DIF_TXFIFO_CFG = aTxFifoCfg;
	DIF_CSREG = aCsReg;
	for (TInt i = 0; i < KDifBmRegCount; ++i)
		(&DIF_BMREG0)[i] = aBmReg[i];
	DIF_RUNCTRL = DIF_RUNCTRL_RUN;
}

void TDifBus::Configure(const TDifWiring& aWiring, const TDisplayBusTiming& aTiming) {
	iWiring = aWiring;
	iWriteFailed = EFalse;
	GPIO_CLC = KModClcRmc1;
	GPIO_PIN(GPIO_DIF_CD) = KGpioDifControl;
	GPIO_PIN(iWiring.iChipSelectPin) = KGpioDifControl;
	GPIO_PIN(GPIO_DIF_WR) = KGpioDifControl;
	GPIO_PIN(GPIO_DIF_RD) = KGpioDifControl;
	GPIO_PIN(GPIO_DIF_D0) = KGpioDifAlt;
	GPIO_PIN(GPIO_DIF_D1) = KGpioDifData;
	GPIO_PIN(GPIO_DIF_D2) = KGpioDifData;
	GPIO_PIN(GPIO_DIF_D3) = KGpioDifData;
	GPIO_PIN(GPIO_DIF_D4) = KGpioDifData;
	GPIO_PIN(GPIO_DIF_D5) = KGpioDifData;
	GPIO_PIN(GPIO_DIF_D6) = KGpioDifData;
	GPIO_PIN(GPIO_DIF_D7) = KGpioDifData;
	SetReset(ETrue);

	DIF_CLC = KModClcRmc1;
	DIF_RUNCTRL = 0;
	DIF_CON = 0;
	DIF_PERREG = DIF_PERREG_DIFPERMODE_PARALLEL;
	DIF_LCDTIM1 = (aTiming.iAddressDelay << DIF_LCDTIM1_ADDRDELAY_SHIFT) |
		(aTiming.iAccessCycle << DIF_LCDTIM1_ACCESSCYCLE_SHIFT) | (aTiming.iDataDelay << DIF_LCDTIM1_DATADELAY_SHIFT);
	DIF_LCDTIM2 = (aTiming.iChipSelectActive << DIF_LCDTIM2_CSACT_SHIFT) |
		(aTiming.iChipSelectInactive << DIF_LCDTIM2_CSDEACT_SHIFT) |
		(aTiming.iStrobeActive << DIF_LCDTIM2_WRRDACT_SHIFT) |
		(aTiming.iStrobeInactive << DIF_LCDTIM2_WRRDDEACT_SHIFT);
	SetDifTransfer(iWiring.iChipSelect | DIF_CSREG_CD | DIF_CSREG_BSCONF_1x8BIT, KDifTxFifoCfgPio, KDifBmRegIdentity);
}

void TDifBus::WriteByte(TBool aCommand, TUint8 aValue) {
	DIF_RUNCTRL = 0;
	DIF_CSREG = iWiring.iChipSelect | DIF_CSREG_BSCONF_1x8BIT | (aCommand ? DIF_CSREG_CD : 0);
	DIF_RUNCTRL = DIF_RUNCTRL_RUN;
	DIF_TXD = aValue;
	if (!WaitDifIdle())
		iWriteFailed = ETrue;
}

void TDifBus::WriteCommand(TUint8 aValue) {
	WriteByte(ETrue, aValue);
}

void TDifBus::WriteData(TUint8 aValue) {
	WriteByte(EFalse, aValue);
}

void TDifBus::HoldControlLines(TBool aCommandHigh, TBool aReadHigh) {
	SetPinOutput(GPIO_DIF_CD, aCommandHigh);
	SetPinOutput(GPIO_DIF_RD, aReadHigh);
}

void TDifBus::ReleaseControlLines() {
	GPIO_PIN(GPIO_DIF_CD) = KGpioDifControl;
	GPIO_PIN(GPIO_DIF_RD) = KGpioDifAlt;
}

void TDifBus::SetReset(TBool aAsserted) {
	SetPinOutput(iWiring.iResetPin, !aAsserted);
}

TBool TDifBus::StartFrameTransfer() {
	if (iWriteFailed) {
		iWriteFailed = EFalse;
		return EFalse;
	}
	if (iClock.Open(EClkDif) != KErrNone)
		return EFalse;
	if (iClock.Enable() != KErrNone) {
		iClock.Close();
		return EFalse;
	}
	SetDifTransfer(iWiring.iChipSelect | DIF_CSREG_BSCONF_4x8BIT, KDifTxFifoCfgDma, KDifBmRegPixelByteSwap);
	return ETrue;
}

void TDifBus::RequestFrameData() {
	DIF_IMSC = DIF_IMSC_TXBREQ;
	DIF_DMAE = DIF_DMAE_TXBREQ;
	DIF_ISR = DIF_ISR_TXBREQ;
}

TBool TDifBus::EndFrameTransfer() {
	DIF_DMAE = 0;
	DIF_IMSC = 0;
	TBool idle = WaitDifIdle();
	SetDifTransfer(iWiring.iChipSelect | DIF_CSREG_BSCONF_1x8BIT, KDifTxFifoCfgPio, KDifBmRegIdentity);
	iClock.Close();
	return idle;
}
