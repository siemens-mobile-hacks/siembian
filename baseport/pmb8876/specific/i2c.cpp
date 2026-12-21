#include <kernel/kern_priv.h>
#include <pmb8876_i2c.h>
#include <drivers/iic_channel.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>

const TUint32 KI2cClcRmc = 4;
const TUint32 KI2cFdivDec = 0x3D;
const TUint32 KI2cFdivInc = 4;

const TUint32 KI2cRequests = I2C_RIS_LSREQ_INT | I2C_RIS_SREQ_INT | I2C_RIS_LBREQ_INT | I2C_RIS_BREQ_INT;
const TUint32 KI2cProtocolEvents = I2C_PIRQSM_AL | I2C_PIRQSM_NACK | I2C_PIRQSM_TX_END | I2C_PIRQSM_RX;
const TUint32 KI2cProtocolClear = I2C_PIRQSC_AM | I2C_PIRQSC_GC | I2C_PIRQSC_MC | I2C_PIRQSC_AL | I2C_PIRQSC_NACK |
	I2C_PIRQSC_TX_END | I2C_PIRQSC_RX;
const TUint32 KI2cFifoErrors = I2C_ERRIRQSC_RXF_UFL | I2C_ERRIRQSC_RXF_OFL | I2C_ERRIRQSC_TXF_UFL |
	I2C_ERRIRQSC_TXF_OFL;
const TUint32 KI2cInterruptClear = KI2cRequests | I2C_ICR_I2C_ERR_INT | I2C_ICR_I2C_P_INT;
const TUint32 KI2cEventInterrupts = I2C_IMSC_I2C_ERR_INT | I2C_IMSC_I2C_P_INT;

const TInt KI2cAbortPolls = 1000;

const TInt KI2cDfcPriority = 0;
const TInt KI2cThreadPriority = 24;
_LIT(KI2cThreadName, "I2cChannel0");

const TInt KI2cVicIrqs[] = {VIC_I2C_SINGLE_REQ_IRQ, VIC_I2C_BURST_REQ_IRQ, VIC_I2C_ERROR_IRQ, VIC_I2C_PROTOCOL_IRQ};

class DPmb8876I2c : public DIicBusChannelMaster {
public:
	static DPmb8876I2c* New();
	virtual TInt DoRequest(TIicBusTransaction* aTransaction);
private:
	DPmb8876I2c();
	virtual TInt DoCreate();
	virtual TInt CheckHdr(TDes8* aHdr);
	virtual TInt HandleSlaveTimeout();
	void ConfigureHardware();
	void SelectAlternatePins(const TPmb8876I2cConfig& aConfig);
	void RestorePins();
	void StartTransfer();
	void SendAddressAndData();
	void ReceiveData();
	void EndTransfer(TInt aResult);
	void ResetPacket();
	static void Isr(TAny* aPtr);
	static void TransferEndDfc(TAny* aPtr);
private:
	TDfc iTransferEndDfc;
	TIicBusTransaction* iTransaction;
	TIicBusTransfer* iTransfer;
	TUint32 iAddress;
	RPmb8876Clock iClock;
	TPmb8876I2cPin iAlternateClock;
	TPmb8876I2cPin iAlternateData;
	TBool iAlternate;
	TUint32 iSavedClock;
	TUint32 iSavedData;
	TBool iRead;
	TBool iAddressPending;
	TUint8* iData;
	TInt iSize;
	TInt iTxRemaining;
	TInt iRxRemaining;
	TBool iReceiving;
	TBool iPacketEnded;
	TInt iResult;
};

DPmb8876I2c::DPmb8876I2c()
	: DIicBusChannelMaster(EI2c, EHalfDuplex),
	iTransferEndDfc(TransferEndDfc, this, KI2cDfcPriority) {
	iChannelNumber = 0;
}

void DPmb8876I2c::ConfigureHardware() {
	GPIO_PIN(GPIO_I2C_SCL) = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PPEN_OPENDRAIN | GPIO_PS_ALT | GPIO_DIR_IN;
	GPIO_PIN(GPIO_I2C_SDA) = GPIO_IS_ALT0 | GPIO_OS_ALT0 | GPIO_PPEN_OPENDRAIN | GPIO_PS_ALT | GPIO_DIR_IN;
	I2C_CLC = KI2cClcRmc << MOD_CLC_RMC_SHIFT;
	I2C_RUNCTRL = 0;
	I2C_ADDRCFG = I2C_ADDRCFG_MnS | I2C_ADDRCFG_SONA | I2C_ADDRCFG_SOPE;
	I2C_FIFOCFG = I2C_FIFOCFG_RXBS_1_WORD | I2C_FIFOCFG_TXBS_1_WORD | I2C_FIFOCFG_RXFA_1 | I2C_FIFOCFG_RXFC |
		I2C_FIFOCFG_TXFC;
	I2C_FDIVCFG = (KI2cFdivDec << I2C_FDIVCFG_DEC_SHIFT) | (KI2cFdivInc << I2C_FDIVCFG_INC_SHIFT);
	I2C_PIRQSM = KI2cProtocolEvents;
	I2C_ERRIRQSM = KI2cFifoErrors;
	I2C_IMSC = 0;
	I2C_RUNCTRL = I2C_RUNCTRL_RUN;
	ResetPacket();
}

void DPmb8876I2c::ResetPacket() {
	I2C_ICR = KI2cInterruptClear;
	I2C_PIRQSC = KI2cProtocolClear;
	I2C_ERRIRQSC = KI2cFifoErrors;
}

TInt DPmb8876I2c::DoCreate() {
	TInt r = iClock.Open(EClkI2c);
	if (r != KErrNone)
		return r;
	r = Kern::DfcQCreate(iDfcQ, KI2cThreadPriority, &KI2cThreadName);
	if (r != KErrNone)
		return r;
	r = Init();
	if (r != KErrNone)
		return r;
	SetDfcQ(iDfcQ);
	iTransferEndDfc.SetDfcQ(iDfcQ);

	ConfigureHardware();
	for (TUint i = 0; i < sizeof(KI2cVicIrqs) / sizeof(KI2cVicIrqs[0]); ++i) {
		r = Interrupt::Bind(KI2cVicIrqs[i], Isr, this);
		if (r < 0)
			return r;
		r = Interrupt::Enable(KI2cVicIrqs[i]);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

TInt DPmb8876I2c::CheckHdr(TDes8* aHdr) {
	if (!aHdr || (aHdr->Length() != sizeof(TConfigI2cV01) && aHdr->Length() != sizeof(TPmb8876I2cConfig)))
		return KErrArgument;
	const TConfigI2cV01* config = reinterpret_cast<const TConfigI2cV01*>(aHdr->Ptr());
	if (config->iAddrType != EI2cAddr7Bit)
		return KErrNotSupported;
	if (aHdr->Length() == sizeof(TPmb8876I2cConfig)) {
		const TPmb8876I2cConfig& pins = *static_cast<const TPmb8876I2cConfig*>(config);
		const TUint KGpioPinCount = 114;
		if (pins.iClock.iId >= KGpioPinCount || pins.iData.iId >= KGpioPinCount)
			return KErrArgument;
		if (pins.iClock.iId == pins.iData.iId)
			return KErrArgument;
	}
	return KErrNone;
}

void DPmb8876I2c::SelectAlternatePins(const TPmb8876I2cConfig& aConfig) {
	iSavedClock = GPIO_PIN(GPIO_I2C_SCL);
	iSavedData = GPIO_PIN(GPIO_I2C_SDA);
	iAlternateClock.iId = aConfig.iClock.iId;
	iAlternateData.iId = aConfig.iData.iId;
	iAlternateClock.iMode = GPIO_PIN(iAlternateClock.iId);
	iAlternateData.iMode = GPIO_PIN(iAlternateData.iId);
	GPIO_PIN(GPIO_I2C_SCL) = GPIO_ENAQ_TRISTATE;
	GPIO_PIN(GPIO_I2C_SDA) = GPIO_ENAQ_TRISTATE;
	GPIO_PIN(iAlternateData.iId) = aConfig.iData.iMode;
	GPIO_PIN(iAlternateClock.iId) = aConfig.iClock.iMode;
	iAlternate = ETrue;
}

void DPmb8876I2c::RestorePins() {
	if (!iAlternate)
		return;
	GPIO_PIN(iAlternateClock.iId) = iAlternateClock.iMode;
	GPIO_PIN(iAlternateData.iId) = iAlternateData.iMode;
	GPIO_PIN(GPIO_I2C_SDA) = iSavedData;
	GPIO_PIN(GPIO_I2C_SCL) = iSavedClock;
	iAlternate = EFalse;
}

TInt DPmb8876I2c::DoRequest(TIicBusTransaction* aTransaction) {
	if (aTransaction == NULL || GetTransactionHeader(aTransaction) == NULL)
		return KErrArgument;
	TIicBusTransfer* transfer = GetTransHalfDuplexTferPtr(aTransaction);
	if (transfer == NULL)
		return KErrArgument;

	const TDes8* header = GetTransactionHeader(aTransaction);
	const TConfigI2cV01* config = reinterpret_cast<const TConfigI2cV01*>(header->Ptr());
	TInt r = iClock.Enable();
	if (r != KErrNone)
		return r;
	r = StartSlaveTimeOutTimer(config->iTimeoutPeriod);
	if (r != KErrNone) {
		iClock.Disable();
		return r;
	}
	iTransaction = aTransaction;
	iTransfer = transfer;
	iAddress = GET_SLAVE_ADDR(aTransaction->GetBusId());
	if (header->Length() == sizeof(TPmb8876I2cConfig))
		SelectAlternatePins(*static_cast<const TPmb8876I2cConfig*>(config));
	StartTransfer();
	return KErrNone;
}

void DPmb8876I2c::StartTransfer() {
	const TDes8* buffer = GetTferBuffer(iTransfer);
	iRead = GetTferType(iTransfer) == TIicBusTransfer::EMasterRead;
	iData = const_cast<TUint8*>(buffer->Ptr());
	iSize = buffer->Length();
	iAddressPending = ETrue;
	iTxRemaining = iRead ? 1 : 1 + iSize;
	iRxRemaining = iRead ? iSize : 0;
	iReceiving = EFalse;
	iPacketEnded = EFalse;

	TInt irq = NKern::DisableAllInterrupts();
	ResetPacket();
	if (iRead)
		I2C_MRPSCTRL = iSize;
	I2C_TPSCTRL = iTxRemaining;
	I2C_IMSC = KI2cRequests | KI2cEventInterrupts;
	NKern::RestoreInterrupts(irq);
}

void DPmb8876I2c::SendAddressAndData() {
	TInt count = Min(iTxRemaining, 4);
	TUint32 word = 0;
	for (TInt offset = 0; offset < count; ++offset) {
		TUint32 byte;
		if (iAddressPending) {
			byte = (iAddress << 1) | (iRead ? 1 : 0);
			iAddressPending = EFalse;
		} else {
			byte = *iData++;
		}
		word |= byte << (offset * 8);
	}
	I2C_TXD = word;
	iTxRemaining -= count;
}

void DPmb8876I2c::ReceiveData() {
	TUint32 word = I2C_RXD;
	TInt count = Min(iRxRemaining, 4);
	for (TInt offset = 0; offset < count; ++offset)
		*iData++ = static_cast<TUint8>(word >> (offset * 8));
	iRxRemaining -= count;
}

void DPmb8876I2c::EndTransfer(TInt aResult) {
	I2C_IMSC = 0;
	iResult = aResult;
	iTransferEndDfc.Add();
}

// A protocol event and a FIFO request keep the interrupt asserted until served: events are acknowledged at once
// and remembered, requests are masked while there is nothing to move.
void DPmb8876I2c::Isr(TAny* aPtr) {
	DPmb8876I2c& me = *static_cast<DPmb8876I2c*>(aPtr);
	TUint32 protocol = I2C_PIRQSS;
	if ((protocol & (I2C_PIRQSS_NACK | I2C_PIRQSS_AL)) != 0 || I2C_ERRIRQSS != 0) {
		me.EndTransfer((protocol & I2C_PIRQSS_NACK) != 0 ? KErrNotFound : KErrGeneral);
		return;
	}
	I2C_PIRQSC = protocol & (I2C_PIRQSC_RX | I2C_PIRQSC_TX_END);
	I2C_ICR = I2C_ICR_I2C_P_INT | I2C_ICR_I2C_ERR_INT;
	if ((protocol & I2C_PIRQSS_RX) != 0 && me.iRxRemaining != 0) {
		me.iReceiving = ETrue;
		I2C_IMSC = KI2cRequests | KI2cEventInterrupts;
	}
	if ((protocol & I2C_PIRQSS_TX_END) != 0)
		me.iPacketEnded = ETrue;

	TUint32 request = I2C_MIS & KI2cRequests;
	if (request != 0) {
		if (me.iTxRemaining != 0) {
			me.SendAddressAndData();
			if (me.iTxRemaining == 0 && !me.iReceiving)
				I2C_IMSC = KI2cEventInterrupts;
		} else if (me.iReceiving && me.iRxRemaining != 0 && (I2C_FFSSTAT & I2C_FFSSTAT_FFS) != 0) {
			me.ReceiveData();
		}
		I2C_ICR = request;
	}

	if (me.iPacketEnded && me.iTxRemaining == 0 && me.iRxRemaining == 0) {
		TBool complete = !me.iRead || (I2C_RPSSTAT & I2C_RPSSTAT_RPS) == static_cast<TUint32>(me.iSize);
		me.EndTransfer(complete ? KErrNone : KErrGeneral);
	}
}

void DPmb8876I2c::TransferEndDfc(TAny* aPtr) {
	DPmb8876I2c& me = *static_cast<DPmb8876I2c*>(aPtr);
	if (me.iTransaction == NULL)
		return;

	if (me.iResult != KErrNone) {
		I2C_ENDDCTRL = I2C_ENDDCTRL_SETEND;
		for (TInt i = 0; i < KI2cAbortPolls && (I2C_BUSSTAT & I2C_BUSSTAT_BS) != I2C_BUSSTAT_BS_FREE; ++i)
			Kern::NanoWait(1000);
		I2C_RUNCTRL = 0;
		I2C_RUNCTRL = I2C_RUNCTRL_RUN;
	}
	me.ResetPacket();

	TIicBusTransfer* next = GetTferNextTfer(me.iTransfer);
	if (me.iResult == KErrNone && next != NULL) {
		me.iTransfer = next;
		me.StartTransfer();
		return;
	}
	me.iTransaction = NULL;
	me.CancelTimeOut();
	me.RestorePins();
	me.iClock.Disable();
	me.CompleteRequest(me.iResult);
}

TInt DPmb8876I2c::HandleSlaveTimeout() {
	I2C_IMSC = 0;
	iTransferEndDfc.Cancel();
	I2C_ENDDCTRL = I2C_ENDDCTRL_SETEND;
	I2C_RUNCTRL = 0;
	I2C_RUNCTRL = I2C_RUNCTRL_RUN;
	ResetPacket();
	iTransaction = NULL;
	RestorePins();
	iClock.Disable();
	return KErrTimedOut;
}

DPmb8876I2c* DPmb8876I2c::New() {
	DPmb8876I2c* channel = new DPmb8876I2c;
	if (channel == NULL)
		return NULL;
	if (channel->DoCreate() != KErrNone) {
		delete channel;
		return NULL;
	}
	return channel;
}

DECLARE_STANDARD_EXTENSION() {
	DPmb8876I2c* channel = DPmb8876I2c::New();
	if (channel == NULL)
		return KErrGeneral;
	DIicBusChannel* channels[] = {channel};
	return DIicBusController::RegisterChannels(channels, 1);
}
