#include <kernel/kern_priv.h>
#include <drivers/comm.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>
#include <pmb8876_cpuvote.h>
#include <pmb8876_clock.h>
#include <pmb8876_uart.h>

_LIT(KPddName, "Comm.Pmb8876");
_LIT(KUartDfcThreadName, "UartDfc");

const TInt KMinimumLddMajorVersion = 1;
const TInt KMinimumLddMinorVersion = 1;
const TInt KMinimumLddBuild = 122;

const TInt KUartDfcThreadPriority = 24;

const TUint32 KUsartClcRmc = 1;
const TUint32 KUsartFdvScale = 512;
const TUint32 KUsartBgMax = 8192;
const TUint32 KUsartFifoSize = 8;
const TUint32 KUsartFifoTriggerLevel = 1;

struct TUsartPort {
	TLinAddr iBase;
	TInt iRxIrq;
	TInt iTxIrq;
	TInt iCtsIrq;
	TLitC8<sizeof("USART0")> iName;
	TBool iDebug;
	TUint32 iControl;
};

static const TUsartPort KUsartPorts[] = {
	{KHwBaseUsart0, VIC_USART0_RX_IRQ, VIC_USART0_TX_IRQ, VIC_USART0_CTS_IRQ, { 6, "USART0" }, ETrue, USART_CON_FEN},
	{KHwBaseUsart1, VIC_USART1_RX_IRQ, VIC_USART1_TX_IRQ, VIC_USART1_CTS_IRQ, { 6, "USART1" }, EFalse, 0},
};

const TInt KUsartPortCount = sizeof(KUsartPorts) / sizeof(KUsartPorts[0]);

struct TBaudRate {
	TBps iRate;
	TUint iCaps;
	TUint32 iBitsPerSecond;
};

static const TBaudRate KBaudRates[] = {
	{EBps1200, KCapsBps1200, 1200},
	{EBps2400, KCapsBps2400, 2400},
	{EBps4800, KCapsBps4800, 4800},
	{EBps9600, KCapsBps9600, 9600},
	{EBps19200, KCapsBps19200, 19200},
	{EBps38400, KCapsBps38400, 38400},
	{EBps57600, KCapsBps57600, 57600},
	{EBps115200, KCapsBps115200, 115200},
	{EBps230400, KCapsBps230400, 230400},
	{EBps460800, KCapsBps460800, 460800},
	{EBps921600, KCapsBps921600, 921600},
};

const TInt KBaudRateCount = sizeof(KBaudRates) / sizeof(KBaudRates[0]);

class DDriverComm : public DPhysicalDevice {
public:
	DDriverComm();
	virtual TInt Install();
	virtual void GetCaps(TDes8& aDes) const;
	virtual TInt Create(DBase*& aChannel, TInt aUnit, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Validate(TInt aUnit, const TDesC8* aInfo, const TVersion& aVer);
};

class DCommPmb8876 : public DComm {
public:
	~DCommPmb8876();
	TInt DoCreate(TInt aUnit);
	virtual TInt Start();
	virtual void Stop(TStopMode aMode);
	virtual void Break(TBool aState);
	virtual void EnableTransmit();
	virtual TUint Signals() const;
	virtual void SetSignals(TUint aSetMask, TUint aClearMask);
	virtual TInt ValidateConfig(const TCommConfigV01& aConfig) const;
	virtual void Configure(TCommConfigV01& aConfig);
	virtual void Caps(TDes8& aCaps) const;
	virtual TInt DisableIrqs();
	virtual void RestoreIrqs(TInt aLevel);
	virtual TDfcQue* DfcQ(TInt aUnit);
	virtual void CheckConfig(TCommConfigV01& aConfig);
private:
	void FillTxFifo();
	void DrainRxFifo();
	static TBool IsTxIdle(TAny* aPtr);
	static void Isr(TAny* aPtr);
private:
	const TUsartPort* iPort;
	TInt iUnit;
	TBool iBound;
	TUsartWiring iWiring;
	TBool iDebugUartClaimed;
	TBool iCpuVoteRegistered;
	TInt iInInterrupt;
	TDynamicDfcQue* iDfcQ;
	TCpuClockVote iCpuVote;
};

static void GetCommCaps(TDes8& aCaps, TUsartWiring aWiring) {
	TCommCaps2 caps;
	caps.FillZ();
	for (TInt i = 0; i < KBaudRateCount; ++i)
		caps().iRate |= KBaudRates[i].iCaps;
	caps().iDataBits = KCapsData7 | KCapsData8;
	caps().iStopBits = KCapsStop1 | KCapsStop2;
	caps().iParity = KCapsParityNone | KCapsParityEven | KCapsParityOdd;
	caps().iFifo = KCapsHasFifo;
	if (aWiring == EUsartRtsCts) {
		caps().iSignals = KCapsSignalCTSSupported | KCapsSignalRTSSupported;
		caps().iHandshake = KCapsObeyCTSSupported | KCapsFreeRTSSupported;
		caps().iNotificationCaps = KNotifySignalsChangeSupported;
	}
	aCaps.FillZ(aCaps.MaxLength());
	aCaps = caps.Left(Min(caps.Length(), aCaps.MaxLength()));
}

static const TBaudRate* FindBaudRate(TBps aRate) {
	for (TInt i = 0; i < KBaudRateCount; ++i) {
		if (KBaudRates[i].iRate == aRate)
			return &KBaudRates[i];
	}
	return NULL;
}

DDriverComm::DDriverComm() {
	iVersion = TVersion(KCommsMajorVersionNumber, KCommsMinorVersionNumber, KCommsBuildVersionNumber);
}

TInt DDriverComm::Install() {
	return SetName(&KPddName);
}

void DDriverComm::GetCaps(TDes8& aDes) const {
	GetCommCaps(aDes, EUsartTwoWire);
}

TInt DDriverComm::Create(DBase*& aChannel, TInt aUnit, const TDesC8* /*aInfo*/, const TVersion& /*aVer*/) {
	DCommPmb8876* channel = new DCommPmb8876;
	aChannel = channel;
	if (channel == NULL)
		return KErrNoMemory;
	return channel->DoCreate(aUnit);
}

TInt DDriverComm::Validate(TInt aUnit, const TDesC8* /*aInfo*/, const TVersion& aVer) {
	if (!Kern::QueryVersionSupported(iVersion, aVer))
		return KErrNotSupported;
	if (!Kern::QueryVersionSupported(aVer, TVersion(KMinimumLddMajorVersion, KMinimumLddMinorVersion,
			KMinimumLddBuild)))
		return KErrNotSupported;
	if (aUnit < 0 || aUnit >= KUsartPortCount)
		return KErrNotSupported;
	return KErrNone;
}

DCommPmb8876::~DCommPmb8876() {
	if (iBound) {
		if (iWiring == EUsartRtsCts) {
			Interrupt::Unbind(iPort->iCtsIrq);
			USART_FCCON(iPort->iBase) = 0;
		}
		Interrupt::Unbind(iPort->iRxIrq);
		Interrupt::Unbind(iPort->iTxIrq);
	}
	if (iDebugUartClaimed)
		Pmb8876Assp::ReleaseDebugUart();
	if (iCpuVoteRegistered)
		iCpuVote.Close();
	if (iDfcQ != NULL)
		iDfcQ->Destroy();
}

TInt DCommPmb8876::DoCreate(TInt aUnit) {
	iUnit = aUnit;
	iPort = &KUsartPorts[aUnit];
	TInt r = Kern::DynamicDfcQCreate(iDfcQ, KUartDfcThreadPriority, KUartDfcThreadName);
	if (r != KErrNone)
		return r;
	r = iCpuVote.Create(iPort->iName);
	if (r != KErrNone)
		return r;
	iCpuVoteRegistered = ETrue;
	if (iPort->iDebug) {
		r = Pmb8876Assp::ClaimDebugUart();
		if (r != KErrNone)
			return r;
		iDebugUartClaimed = ETrue;
	}

	r = Interrupt::Bind(iPort->iRxIrq, Isr, this);
	if (r != KErrNone)
		return r;
	r = Interrupt::Bind(iPort->iTxIrq, Isr, this);
	if (r != KErrNone) {
		Interrupt::Unbind(iPort->iRxIrq);
		return r;
	}
	iWiring = ConfigureUsartPins(aUnit);
	if (iWiring == EUsartRtsCts) {
		r = Interrupt::Bind(iPort->iCtsIrq, Isr, this);
		if (r != KErrNone) {
			Interrupt::Unbind(iPort->iTxIrq);
			Interrupt::Unbind(iPort->iRxIrq);
			return r;
		}
	}
	iBound = ETrue;
	USART_CLC(iPort->iBase) = KUsartClcRmc << MOD_CLC_RMC_SHIFT;
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&USART_IMSC(iPort->iBase)), USART_IMSC_RX | USART_IMSC_TX | USART_IMSC_CTS, 0);
	return KErrNone;
}

TDfcQue* DCommPmb8876::DfcQ(TInt aUnit) {
	return aUnit == iUnit ? iDfcQ : NULL;
}

TInt DCommPmb8876::Start() {
	iCpuVote.Request(ECpu104MHz);
	iTransmitting = EFalse;
	USART_ICR(iPort->iBase) = USART_ICR_RX | USART_ICR_TX | USART_ICR_CTS;
	TUint32 mask = USART_IMSC_RX | USART_IMSC_TX;
	if (iWiring == EUsartRtsCts)
		mask |= USART_IMSC_CTS;
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&USART_IMSC(iPort->iBase)), 0, mask);
	iLdd->UpdateSignals(Signals());
	if (iWiring == EUsartRtsCts)
		Interrupt::Enable(iPort->iCtsIrq);
	Interrupt::Enable(iPort->iRxIrq);
	Interrupt::Enable(iPort->iTxIrq);
	return KErrNone;
}

TBool DCommPmb8876::IsTxIdle(TAny* aPtr) {
	DCommPmb8876& me = *static_cast<DCommPmb8876*>(aPtr);
	return (USART_FSTAT(me.iPort->iBase) & USART_FSTAT_TXFFL) == 0;
}

void DCommPmb8876::Stop(TStopMode aMode) {
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&USART_IMSC(iPort->iBase)), USART_IMSC_RX | USART_IMSC_TX | USART_IMSC_CTS, 0);
	if (iWiring == EUsartRtsCts)
		Interrupt::Disable(iPort->iCtsIrq);
	Interrupt::Disable(iPort->iRxIrq);
	Interrupt::Disable(iPort->iTxIrq);
	iTransmitting = EFalse;
	if (aMode == EStopEmergency)
		return;
	Kern::PollingWait(IsTxIdle, this, 3, 100);
	iCpuVote.Release();
}

// The module has no break command: TXINV inverts the idle (mark) level of TXD into a break
void DCommPmb8876::Break(TBool aState) {
	TLinAddr abcon = reinterpret_cast<TLinAddr>(&USART_ABCON(iPort->iBase));
	AsspRegister::Modify32(abcon, USART_ABCON_TXINV, aState ? USART_ABCON_TXINV : 0);
}

void DCommPmb8876::FillTxFifo() {
	while (((USART_FSTAT(iPort->iBase) & USART_FSTAT_TXFFL) >> USART_FSTAT_TXFFL_SHIFT) < KUsartFifoSize) {
		TInt c = TransmitIsr();
		if (c == KTxNoChar) {
			iTransmitting = EFalse;
			return;
		}
		USART_TXB(iPort->iBase) = c;
	}
}

void DCommPmb8876::EnableTransmit() {
	if (__e32_atomic_swp_ord32(&iTransmitting, 1))
		return;

	TInt irq = 0;
	if (!iInInterrupt) {
		NKern::Lock();
		irq = NKern::DisableAllInterrupts();
	}
	FillTxFifo();
	CheckTxBuffer();
	if (!iInInterrupt) {
		NKern::RestoreInterrupts(irq);
		NKern::Unlock();
	}
}

TUint DCommPmb8876::Signals() const {
	TUint signals = KSignalDSR | KSignalDCD;
	if (iWiring == EUsartTwoWire || (USART_FCSTAT(iPort->iBase) & USART_FCSTAT_CTS))
		signals |= KSignalCTS;
	return signals;
}

void DCommPmb8876::SetSignals(TUint aSetMask, TUint aClearMask) {
	if (iWiring != EUsartRtsCts)
		return;

	TUint handshake = iLdd->iConfig.iHandshake;
	TUint32 clear = USART_FCCON_CTSEN;
	TUint32 set = 0;
	if (handshake & KConfigObeyCTS)
		set |= USART_FCCON_CTSEN;
	if (((aSetMask | aClearMask) & KSignalRTS) || (handshake & KConfigFreeRTS))
		clear |= USART_FCCON_RTSEN;
	if (aSetMask & KSignalRTS) {
		set |= USART_FCCON_RTS;
		if (!(handshake & KConfigFreeRTS))
			set |= USART_FCCON_RTSEN;
	} else if (aClearMask & KSignalRTS) {
		clear |= USART_FCCON_RTS;
	}
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&USART_FCCON(iPort->iBase)), clear, set);
}

TInt DCommPmb8876::ValidateConfig(const TCommConfigV01& aConfig) const {
	if (!FindBaudRate(aConfig.iRate))
		return KErrNotSupported;
	if (aConfig.iDataBits != EData8 && aConfig.iDataBits != EData7)
		return KErrNotSupported;
	if (aConfig.iDataBits == EData7 && aConfig.iParity == EParityNone)
		return KErrNotSupported;
	if (aConfig.iParity != EParityNone && aConfig.iParity != EParityEven && aConfig.iParity != EParityOdd)
		return KErrNotSupported;
	if (aConfig.iStopBits != EStop1 && aConfig.iStopBits != EStop2)
		return KErrNotSupported;
	if (aConfig.iSIREnable == ESIREnable)
		return KErrNotSupported;
	return KErrNone;
}

void DCommPmb8876::CheckConfig(TCommConfigV01& aConfig) {
	aConfig.iRate = EBps115200;
	aConfig.iDataBits = EData8;
	aConfig.iStopBits = EStop1;
	aConfig.iParity = EParityNone;
	aConfig.iHandshake = 0;
	aConfig.iFifo = EFifoEnable;
	aConfig.iSIREnable = ESIRDisable;
}

void DCommPmb8876::Configure(TCommConfigV01& aConfig) {
	Kern::PollingWait(IsTxIdle, this, 3, 100);

	TUint32 maxBaudRate = KHwFpi1Hz / 16;
	TUint32 baudRate = FindBaudRate(aConfig.iRate)->iBitsPerSecond;
	TUint32 divider = Min(maxBaudRate / baudRate, KUsartBgMax);
	TUint32 fraction = static_cast<TUint32>((static_cast<TUint64>(baudRate) * divider * KUsartFdvScale +
		maxBaudRate / 2) / maxBaudRate);

	TUint32 con = USART_CON_REN | USART_CON_FDE | iPort->iControl;
	if (aConfig.iDataBits == EData7)
		con |= USART_CON_M_ASYNC_PARITY_7BIT;
	else if (aConfig.iParity != EParityNone)
		con |= USART_CON_M_ASYNC_PARITY_8BIT;
	else
		con |= USART_CON_M_ASYNC_8BIT;
	if (aConfig.iParity != EParityNone)
		con |= USART_CON_PEN;
	if (aConfig.iParity == EParityOdd)
		con |= USART_CON_ODD;
	if (aConfig.iStopBits == EStop2)
		con |= USART_CON_STP_TWO;

	TLinAddr base = iPort->iBase;
	if (iWiring == EUsartRtsCts) {
		TUint32 flow = (KUsartFifoSize - 1) << USART_FCCON_RTS_TRIGGER_SHIFT;
		if ((aConfig.iHandshake & KConfigFreeRTS) && (iLdd->iSignals & KSignalRTS))
			flow |= USART_FCCON_RTS;
		USART_FCCON(base) = flow;
	}
	USART_CON(base) = con;
	USART_FDV(base) = fraction == KUsartFdvScale ? 0 : fraction;
	USART_BG(base) = divider - 1;
	USART_CON(base) = con | USART_CON_CON_R;
	USART_WHBCON(base) = USART_WHBCON_SETREN;
	USART_RXFCON(base) = USART_RXFCON_RXFEN | (KUsartFifoTriggerLevel << USART_RXFCON_RXFITL_SHIFT) |
		USART_RXFCON_RXFFLU;
	USART_TXFCON(base) = USART_TXFCON_TXFEN | (KUsartFifoTriggerLevel << USART_TXFCON_TXFITL_SHIFT) |
		USART_TXFCON_TXFFLU;
}

void DCommPmb8876::Caps(TDes8& aCaps) const {
	GetCommCaps(aCaps, iWiring);
}

TInt DCommPmb8876::DisableIrqs() {
	return NKern::DisableInterrupts(1);
}

void DCommPmb8876::RestoreIrqs(TInt aLevel) {
	NKern::RestoreInterrupts(aLevel);
}

// The error flags in USART_CON belong to the character at the head of the receive FIFO
void DCommPmb8876::DrainRxFifo() {
	TLinAddr base = iPort->iBase;
	TUint rx[KUsartFifoSize];
	TInt count = 0;
	TInt xonXoff = 0;
	while ((USART_FSTAT(base) & USART_FSTAT_RXFFL) != 0 && count < static_cast<TInt>(KUsartFifoSize)) {
		TUint32 con = USART_CON(base);
		TUint c = USART_RXB(base) & 0xFF;
		if ((con & USART_CON_PE) != 0)
			c |= KReceiveIsrParityError;
		if ((con & USART_CON_FE) != 0)
			c |= KReceiveIsrFrameError;
		if ((con & USART_CON_OE) != 0)
			c |= KReceiveIsrOverrunError;
		if (c == iLdd->iRxXonChar)
			xonXoff = 1;
		else if (c == iLdd->iRxXoffChar)
			xonXoff = -1;
		else
			rx[count++] = c;
	}
	ReceiveIsr(rx, count, xonXoff);
}

void DCommPmb8876::Isr(TAny* aPtr) {
	DCommPmb8876& me = *static_cast<DCommPmb8876*>(aPtr);
	TLinAddr base = me.iPort->iBase;
	me.iInInterrupt = 1;
	TUint32 pending = USART_MIS(base);
	if (pending & USART_MIS_CTS) {
		USART_ICR(base) = USART_ICR_CTS;
		me.StateIsr(me.Signals());
	}
	if ((pending & USART_MIS_RX) != 0) {
		USART_ICR(base) = USART_ICR_RX;
		me.DrainRxFifo();
	}
	if ((pending & USART_MIS_TX) != 0) {
		USART_ICR(base) = USART_ICR_TX;
		if (me.iTransmitting)
			me.FillTxFifo();
		me.CheckTxBuffer();
	}
	me.iInInterrupt = 0;
}

DECLARE_STANDARD_PDD() {
	return new DDriverComm;
}
