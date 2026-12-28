#include <kernel/kern_priv.h>
#include <assp.h>
#include <drivers/dma.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>
#include <pmb8876_clock_client.h>
#include <pmb8876_dma.h>
#include <pmb8876_sim.h>
#include <sim_transport.h>
#include "sim_atr.h"

const TInt KSimHeaderSize = 5;
const TInt KSimMaxResponse = 256;
const TInt KSimClockDivider = 4;
const TInt KSimDefaultBrf = 372 / 4;
const TInt KSimRxSpacing = 0x28;
const TUint KSimClear = SIM_ICR_ERR | SIM_ICR_IN | SIM_ICR_OK;

class DPmb8876Sim : public DBase {
public:
	~DPmb8876Sim();
	TInt Open();
	TInt Exchange(const TSimCommandHeader& aHeader, const TDesC8& aSend, TDes8& aReceive);
private:
	RPmb8876Clock iClock;
	static void ReceiveAtr(TAny* aSelf);
	TInt WaitForAtr();
	static void DmaDone(DDmaRequest::TResult aResult, TAny* aSelf);
	static TBool CommandComplete(TAny* aSelf);
	TInt Activate();
	TInt Prepare(DDmaRequest& aRequest, TInt aOffset, TInt aSize, TBool aReceive);
	TBool iBound;
	DSharedIoBuffer* iBuffer;
	TDmaChannel* iChannel;
	DDmaRequest* iTx;
	DDmaRequest* iRx;
	TUint8 iAtr[33];
	volatile TInt iAtrLength;
	volatile TInt iPending;
};

static DPmb8876Sim* PoweredSim;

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
	iClock.Close();
	NKern::ThreadEnterCS();
	delete iBuffer;
	NKern::ThreadLeaveCS();
}

TInt DPmb8876Sim::Open() {
	TInt r = iClock.Open(EClkSim);
	if (r == KErrNone)
		r = iClock.Enable();
	if (r != KErrNone)
		return r;
	r = Interrupt::Bind(VIC_SIM_OK_IRQ, ReceiveAtr, this);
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

TInt DPmb8876Sim::WaitForAtr() {
	TSimAtrTimer timer(STM_TIM0);
	for (;;) {
		TInt count = iAtrLength;
		if ((SIM_STAT & KSimErrors) || count >= (TInt)sizeof(iAtr))
			return KErrNone;
		TInt length = SimAtrLength(iAtr, count);
		if (length < 0 || (length > 0 && count >= length))
			return KErrNone;
		if (!Kern::PowerGood())
			return KErrBadPower;
		if (timer.Expired(STM_TIM0, count))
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
	TUint status = SIM_STAT;
	r = SimAtrResult(r, status, iAtr, iAtrLength, sizeof(iAtr));
	if (r != KErrNone) {
		Kern::Printf("SIM: ATR failed %d, received %d bytes, status %08x", r, iAtrLength, status);
		return r;
	}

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

TInt DPmb8876Sim::Exchange(const TSimCommandHeader& aHeader, const TDesC8& aSend, TDes8& aReceive) {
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
	buffer[0] = aHeader.iClass;
	buffer[1] = aHeader.iInstruction;
	buffer[2] = aHeader.iP1;
	buffer[3] = aHeader.iP2;
	buffer[4] = tx + rx;
	if (tx)
		memcpy(buffer + KSimHeaderSize, aSend.Ptr(), tx);
	iPending = rx ? 2 : 1;
	SIM_ICR = KSimClear;
	SIM_DMAE = SIM_DMAE_OK;
	SIM_INS = aHeader.iInstruction | (rx ? SIM_INS_INSDIR : 0);
	SIM_P3 = buffer[4];
	r = iTx->Queue();
	if (r == KErrNone && rx)
		r = iRx->Queue();
	if (r == KErrNone)
		r = Kern::PollingWait(CommandComplete, this, 1, 1000);
	SIM_DMAE = 0;
	TUint simStatus = r == KErrTimedOut ? SIM_STAT : 0;
	TInt pending = iPending;
	iChannel->CancelAll();
	if (tx)
		memclr(buffer + KSimHeaderSize, tx);
	if (r == KErrTimedOut)
		Kern::Printf("SIM: T=0 timeout, INS %02x, status %08x, pending DMA %d", aHeader.iInstruction, simStatus, pending);
	if (r != KErrNone)
		return r;
	if (iPending < 0 || (SIM_STAT & KSimErrors))
		return KErrCorrupt;
	TInt status = (SIM_SW1 << 8) | SIM_SW2;
	if (rx && HasResponseData(status))
		aReceive.Copy(buffer + KSimHeaderSize, rx);
	return status;
}

EXPORT_C TInt SimTransport::PowerOn() {
	if (PoweredSim)
		return KErrInUse;
	DPmb8876Sim* sim = new DPmb8876Sim;
	if (!sim)
		return KErrNoMemory;
	TInt r = sim->Open();
	if (r != KErrNone) {
		delete sim;
		return r;
	}
	PoweredSim = sim;
	return KErrNone;
}

EXPORT_C void SimTransport::PowerOff() {
	DPmb8876Sim* sim = PoweredSim;
	PoweredSim = NULL;
	delete sim;
}

EXPORT_C TInt SimTransport::Exchange(const TSimCommandHeader& aHeader, const TDesC8& aSend, TDes8& aReceive) {
	return PoweredSim->Exchange(aHeader, aSend, aReceive);
}

DECLARE_STANDARD_EXTENSION() {
	return KErrNone;
}
