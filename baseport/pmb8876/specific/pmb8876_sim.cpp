#include <pmb8876_sim.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_dma.h>

const TUint32 KSimAtrStartUs = 1000000;
const TUint32 KSimAtrGapUs = 100000;
const TInt KSimHeaderSize = 5;
const TInt KSimMaxResponse = 256;
const TInt KSimClockDivider = 4;
const TInt KSimDefaultBrf = 372 / 4;
const TInt KSimRxSpacing = 0x28;
const TUint KSimErrors = SIM_STAT_OVRRUN | SIM_STAT_PARINT;
const TUint KSimClear = SIM_ICR_ERR | SIM_ICR_IN | SIM_ICR_OK;

DPmb8876Sim::~DPmb8876Sim() {
	if (iBound) {
		SIM_IMSC = 0;
		SIM_DMAE = 0;
		SIM_CON = 0;
		SIM_IRQEN = 0;
		SIM_ICR = KSimClear;
		Interrupt::Unbind(VIC_SIM_OK_IRQ);
		SimBoardSetPower(EFalse);
	}
	if (iChannel) {
		iChannel->CancelAll();
		delete iRx;
		delete iTx;
		iChannel->Close();
	}
	NKern::ThreadEnterCS();
	delete iBuffer;
	NKern::ThreadLeaveCS();
}

TInt DPmb8876Sim::Open() {
	TInt r = Interrupt::Bind(VIC_SIM_OK_IRQ, ReceiveAtr, this);
	if (r != KErrNone)
		return r;
	iBound = ETrue;
	r = Activate();
	if (r != KErrNone)
		return r;

	NKern::ThreadEnterCS();
	r = DSharedIoBuffer::New(iBuffer, Kern::RoundToPageSize(KSimHeaderSize + KSimMaxResponse),
		EMapAttrSupRw | EMapAttrFullyBlocking);
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		return r;
	TDmaChannel::SCreateInfo info;
	info.iCookie = EDmaChannelSim;
	info.iDesCount = 2;
	info.iDfcQ = Kern::DfcQue0();
	info.iDfcPriority = 2;
	r = TDmaChannel::Open(info, iChannel);
	if (r != KErrNone)
		return r;
	iTx = new DDmaRequest(*iChannel, DmaDone, this);
	iRx = new DDmaRequest(*iChannel, DmaDone, this);
	return iTx && iRx ? KErrNone : KErrNoMemory;
}

void DPmb8876Sim::ReceiveAtr(TAny* aSelf) {
	DPmb8876Sim& sim = *static_cast<DPmb8876Sim*>(aSelf);
	TInt index = sim.iAtrLength;
	TUint8 value = SIM_RXB;
	SIM_ICR = SIM_ICR_OK;
	if (index < (TInt)sizeof(sim.iAtr))
		sim.iAtr[index] = value;
	sim.iAtrLength = index + 1;
}

static TInt AtrLength(const TUint8* aAtr, TInt aCount) {
	if (aCount < 2)
		return 0;
	if (aAtr[0] != 0x3B)
		return KErrNotSupported;
	TUint8 format = aAtr[1];
	TInt offset = 2;
	for (;;) {
		for (TUint mask = 0x10; mask <= 0x40; mask <<= 1) {
			if (format & mask)
				++offset;
		}
		if (!(format & 0x80))
			return offset + (aAtr[1] & 15);
		if (offset >= aCount)
			return 0;
		format = aAtr[offset++];
		if (format & 15)
			return KErrNotSupported;
	}
}

TInt DPmb8876Sim::WaitForAtr() {
	TUint32 start = STM_TIM0;
	TInt received = 0;
	for (;;) {
		TInt count = iAtrLength;
		if ((SIM_STAT & KSimErrors) || count >= (TInt)sizeof(iAtr))
			return KErrNone;
		TInt length = AtrLength(iAtr, count);
		if (length && count >= length)
			return KErrNone;
		if (!Kern::PowerGood())
			return KErrBadPower;
		TUint32 now = STM_TIM0;
		if (count != received) {
			received = count;
			start = now;
		}
		if (now - start >= (count ? KSimAtrGapUs : KSimAtrStartUs))
			return KErrTimedOut;
		NKern::Sleep(1);
	}
}

TInt DPmb8876Sim::Activate() {
	SIM_CLC = KSimClockDivider << MOD_CLC_RMC_SHIFT;
	SIM_CON = 0;
	SIM_BRF = KSimDefaultBrf;
	SIM_RXSPC = KSimRxSpacing;
	SIM_DMAE = 0;
	SIM_IRQEN = SIM_IRQEN_ENOKINT | SIM_IRQEN_ENPAR | SIM_IRQEN_ENOVR;
	SIM_IMSC = 0;
	SIM_ICR = KSimClear;
	SIM_CON = SIM_CON_SIMEN;
	TInt r = SimBoardSetPower(ETrue);
	if (r != KErrNone)
		return r;
	NKern::Sleep(NKern::TimerTicks(255));
	SIM_CON |= SIM_CON_SIMVCC;
	SIM_CON |= SIM_CON_SIMIOL | SIM_CON_ERROFF;
	SIM_CON |= SIM_CON_SIMON;
	NKern::Sleep(NKern::TimerTicks(100));
	SIM_CON |= SIM_CON_UARTON;
	NKern::Sleep(NKern::TimerTicks(5));

	r = Interrupt::Enable(VIC_SIM_OK_IRQ);
	if (r != KErrNone)
		return r;
	SIM_IMSC = SIM_IMSC_OK;
	SIM_CON |= SIM_CON_SIMRST;
	r = WaitForAtr();
	SIM_IMSC = 0;
	Interrupt::Disable(VIC_SIM_OK_IRQ);
	if (r == KErrTimedOut && !iAtrLength)
		return KErrNotFound;
	if (r != KErrNone)
		return r;
	if ((SIM_STAT & KSimErrors) || iAtrLength > (TInt)sizeof(iAtr))
		return KErrCorrupt;
	TInt length = AtrLength(iAtr, iAtrLength);
	if (length < 0)
		return length;
	if (length != iAtrLength)
		return KErrCorrupt;

	SIM_IRQEN = SIM_IRQEN_ENOVR | SIM_IRQEN_ENT0END;
	SIM_CON = (SIM_CON | SIM_CON_SIMT0) & ~(SIM_CON_ERROFF | SIM_CON_RPTOFF);
	return KErrNone;
}

TInt DPmb8876Sim::Prepare(DDmaRequest& aRequest, TInt aOffset, TInt aSize, TBool aReceive) {
	TDmaTransferConfig buffer(Epoc::LinearToPhysical(iBuffer->iAddress + aOffset),
		KDmaMemAddr | KDmaPhysAddr | KDmaMemIsContiguous);
	TDmaTransferConfig port(aReceive ? KHwPhysSimRx : KHwPhysSimTx, KDmaPhysAddr, KDmaAddrModeConstant);
	TDmaTransferArgs args = aReceive ? TDmaTransferArgs(port, buffer) : TDmaTransferArgs(buffer, port);
	args.iTransferCount = aSize;
	return aRequest.Fragment(args);
}

void DPmb8876Sim::DmaDone(DDmaRequest::TResult aResult, TAny* aSelf) {
	DPmb8876Sim& sim = *static_cast<DPmb8876Sim*>(aSelf);
	if (aResult == DDmaRequest::EOk)
		--sim.iPending;
	else
		sim.iPending = KErrGeneral;
}

static TBool HasResponseData(TUint32 aStatus) {
	return aStatus == 0x9000 || (aStatus & 0xFF00) == 0x9100;
}

TBool DPmb8876Sim::CommandComplete(TAny* aSelf) {
	DPmb8876Sim& sim = *static_cast<DPmb8876Sim*>(aSelf);
	TUint32 status = SIM_STAT;
	if (sim.iPending < 0 || (status & KSimErrors))
		return ETrue;
	if (!(status & SIM_STAT_T0END))
		return EFalse;
	return !sim.iPending || !HasResponseData((SIM_SW1 << 8) | SIM_SW2);
}

TInt DPmb8876Sim::Command(TUint8 aIns, TUint8 aP1, TUint8 aP2, const TDesC8& aSend, TDes8& aReceive) {
	TInt tx = aSend.Length();
	TInt rx = aReceive.Length();
	if ((tx && rx) || tx > 255 || rx > KSimMaxResponse)
		return KErrArgument;
	TInt r = Prepare(*iTx, 0, KSimHeaderSize + tx, EFalse);
	if (r == KErrNone && rx)
		r = Prepare(*iRx, KSimHeaderSize, rx, ETrue);
	if (r != KErrNone)
		return r;

	TUint8* buffer = reinterpret_cast<TUint8*>(iBuffer->iAddress);
	buffer[0] = 0xA0;
	buffer[1] = aIns;
	buffer[2] = aP1;
	buffer[3] = aP2;
	buffer[4] = tx + rx;
	if (tx)
		memcpy(buffer + KSimHeaderSize, aSend.Ptr(), tx);
	iPending = rx ? 2 : 1;
	SIM_ICR = KSimClear;
	SIM_INS = aIns | (rx ? SIM_INS_INSDIR : 0);
	SIM_P3 = buffer[4];
	r = iTx->Queue();
	if (r == KErrNone && rx)
		r = iRx->Queue();
	if (r == KErrNone) {
		SIM_DMAE = SIM_DMAE_OK;
		r = Kern::PollingWait(CommandComplete, this, 1, 1000);
	}
	SIM_DMAE = 0;
	iChannel->CancelAll();
	if (tx)
		memclr(buffer + KSimHeaderSize, tx);
	if (r != KErrNone)
		return r;
	if (iPending < 0 || (SIM_STAT & KSimErrors))
		return KErrCorrupt;
	TInt status = (SIM_SW1 << 8) | SIM_SW2;
	if (rx && HasResponseData(status))
		aReceive.Copy(buffer + KSimHeaderSize, rx);
	return status;
}
