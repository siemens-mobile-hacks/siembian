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
const TInt KSimCommandMs = 1000;
const TUint KSimClear = SIM_ICR_ERR | SIM_ICR_IN | SIM_ICR_OK;
_LIT(KSimWakeName, "SimWake");

class DPmb8876Sim : public DBase {
public:
	DPmb8876Sim();
	TInt Create();
	TInt PowerOn();
	void PowerOff();
	TInt Exchange(const TSimCommandHeader& aHeader, const TDesC8& aSend, TDes8& aReceive);
private:
	static void ReceiveAtr(TAny* aSelf);
	static void LatchStatus(TAny* aSelf);
	static void DmaDone(DDmaRequest::TResult aResult, TAny* aSelf);
	static void Wake(TAny* aSelf);
	TInt OpenDma();
	TInt Activate();
	TInt WaitForAtr();
	TBool IsCommandComplete() const;
	TInt WaitForCommand();
	TInt Prepare(DDmaRequest& aRequest, TInt aOffset, TInt aSize, TBool aReceive);
	RPmb8876Clock iClock;
	TUint32 iOwned;
	TDfc iWakeDfc;
	DSemaphore* iWake;
	DSharedIoBuffer* iBuffer;
	TDmaChannel* iChannel;
	DDmaRequest* iTx;
	DDmaRequest* iRx;
	TUint8 iAtr[33];
	volatile TInt iAtrLength;
	volatile TInt iPending;
	volatile TUint iStatus;
};

static DPmb8876Sim* TheSim;

// The owner's thread waits on iWake, so the interrupts signal it from the kernel's DFC thread
DPmb8876Sim::DPmb8876Sim()
	: iWakeDfc(Wake, this, Kern::DfcQue0(), 1) {
}

TInt DPmb8876Sim::Create() {
	TInt r = iClock.Open(EClkSim);
	if (r == KErrNone)
		r = Kern::SemaphoreCreate(iWake, KSimWakeName, 0);
	if (r == KErrNone)
		r = DSharedIoBuffer::New(iBuffer, Kern::RoundToPageSize(KSimHeaderSize + KSimMaxResponse),
			EMapAttrSupRw | EMapAttrFullyBlocking);
	if (r == KErrNone)
		r = Interrupt::Bind(VIC_SIM_OK_IRQ, ReceiveAtr, this);
	if (r == KErrNone)
		r = Interrupt::Bind(VIC_SIM_ERR_IRQ, LatchStatus, this);
	return r;
}

TInt DPmb8876Sim::PowerOn() {
	if (__e32_atomic_swp_ord32(&iOwned, ETrue))
		return KErrInUse;
	TInt r = iClock.Enable();
	if (r != KErrNone) {
		__e32_atomic_store_rel32(&iOwned, EFalse);
		return r;
	}
	r = Activate();
	if (r == KErrNone)
		r = OpenDma();
	if (r != KErrNone)
		PowerOff();
	return r;
}

void DPmb8876Sim::PowerOff() {
	SIM_IMSC = 0;
	Interrupt::Disable(VIC_SIM_OK_IRQ);
	Interrupt::Disable(VIC_SIM_ERR_IRQ);
	SIM_DMAE = 0;
	SIM_CON = 0;
	SIM_IRQEN = 0;
	SIM_ICR = KSimClear;
	SimBoardSetPower(EFalse);
	if (iChannel) {
		iChannel->CancelAll();
		delete iRx;
		iRx = NULL;
		delete iTx;
		iTx = NULL;
		iChannel->Close();
		iChannel = NULL;
	}
	iClock.Disable();
	__e32_atomic_store_rel32(&iOwned, EFalse);
}

TInt DPmb8876Sim::OpenDma() {
	TDmaChannel::SCreateInfo info;
	info.iCookie = EDmaChannelSim;
	info.iDesCount = 2;
	info.iDfcQ = Kern::DfcQue0();
	info.iDfcPriority = 2;
	TInt r = TDmaChannel::Open(info, iChannel);
	if (r != KErrNone)
		return r;
	iTx = new DDmaRequest(*iChannel, DmaDone, this);
	iRx = new DDmaRequest(*iChannel, DmaDone, this);
	return iTx && iRx ? KErrNone : KErrNoMemory;
}

void DPmb8876Sim::Wake(TAny* aSelf) {
	Kern::SemaphoreSignal(*static_cast<DPmb8876Sim*>(aSelf)->iWake);
}

void DPmb8876Sim::ReceiveAtr(TAny* aSelf) {
	DPmb8876Sim& sim = *static_cast<DPmb8876Sim*>(aSelf);
	TInt index = sim.iAtrLength;
	TUint8 value = SIM_RXB;
	SIM_ICR = SIM_ICR_OK;
	if (index < (TInt)sizeof(sim.iAtr))
		sim.iAtr[index] = value;
	sim.iAtrLength = index + 1;
	sim.iWakeDfc.Add();
}

// The interrupt clear register clears the status bits too
void DPmb8876Sim::LatchStatus(TAny* aSelf) {
	DPmb8876Sim& sim = *static_cast<DPmb8876Sim*>(aSelf);
	sim.iStatus |= SIM_STAT;
	SIM_ICR = SIM_ICR_ERR;
	sim.iWakeDfc.Add();
}

TInt DPmb8876Sim::WaitForAtr() {
	for (;;) {
		TInt count = iAtrLength;
		if ((iStatus & KSimErrors) || count >= (TInt)sizeof(iAtr))
			return KErrNone;
		TInt length = SimAtrLength(iAtr, count);
		if (length < 0 || (length > 0 && count >= length))
			return KErrNone;
		if (!Kern::PowerGood())
			return KErrBadPower;
		TInt r = Kern::SemaphoreWait(*iWake, NKern::TimerTicks(SimAtrTimeoutMs(count)));
		if (r == KErrTimedOut && iAtrLength == count)
			return KErrTimedOut;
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

	iAtrLength = 0;
	iStatus = 0;
	Interrupt::Enable(VIC_SIM_OK_IRQ);
	Interrupt::Enable(VIC_SIM_ERR_IRQ);
	SIM_IMSC = SIM_IMSC_OK | SIM_IMSC_ERR;
	SIM_CON |= SIM_CON_SIMRST;
	r = WaitForAtr();
	SIM_IMSC = SIM_IMSC_ERR;
	TUint status = iStatus;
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
	sim.iWakeDfc.Enque();
}

static TBool HasResponseData(TUint32 aStatus) {
	return aStatus == 0x9000 || (aStatus & 0xFF00) == 0x9100;
}

TBool DPmb8876Sim::IsCommandComplete() const {
	if (iPending < 0 || (iStatus & KSimErrors))
		return ETrue;
	if (!(iStatus & SIM_STAT_T0END))
		return EFalse;
	return !iPending || !HasResponseData((SIM_SW1 << 8) | SIM_SW2);
}

TInt DPmb8876Sim::WaitForCommand() {
	TUint32 start = NKern::TickCount();
	TInt limit = NKern::TimerTicks(KSimCommandMs);
	while (!IsCommandComplete()) {
		TInt elapsed = NKern::TickCount() - start;
		if (elapsed >= limit)
			return KErrTimedOut;
		Kern::SemaphoreWait(*iWake, limit - elapsed);
	}
	return KErrNone;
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
	iStatus = 0;
	SIM_DMAE = SIM_DMAE_OK;
	SIM_INS = aHeader.iInstruction | (rx ? SIM_INS_INSDIR : 0);
	SIM_P3 = buffer[4];
	r = iTx->Queue();
	if (r == KErrNone && rx)
		r = iRx->Queue();
	if (r == KErrNone)
		r = WaitForCommand();
	SIM_DMAE = 0;
	TInt pending = iPending;
	iChannel->CancelAll();
	if (tx)
		memclr(buffer + KSimHeaderSize, tx);
	if (r == KErrTimedOut)
		Kern::Printf("SIM: T=0 timeout, INS %02x, status %08x, pending DMA %d", aHeader.iInstruction, iStatus, pending);
	if (r != KErrNone)
		return r;
	if (pending < 0 || (iStatus & KSimErrors))
		return KErrCorrupt;
	TInt status = (SIM_SW1 << 8) | SIM_SW2;
	if (rx && HasResponseData(status))
		aReceive.Copy(buffer + KSimHeaderSize, rx);
	return status;
}

EXPORT_C TInt SimTransport::PowerOn() {
	return TheSim->PowerOn();
}

EXPORT_C void SimTransport::PowerOff() {
	TheSim->PowerOff();
}

EXPORT_C TInt SimTransport::Exchange(const TSimCommandHeader& aHeader, const TDesC8& aSend, TDes8& aReceive) {
	return TheSim->Exchange(aHeader, aSend, aReceive);
}

DECLARE_STANDARD_EXTENSION() {
	TheSim = new DPmb8876Sim;
	if (!TheSim)
		return KErrNoMemory;
	return TheSim->Create();
}
