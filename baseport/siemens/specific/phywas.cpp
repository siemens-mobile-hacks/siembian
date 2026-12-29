#include <kernel/kern_priv.h>
#include <assp.h>
#include <drivers/gpio.h>
#include <pmb8876.h>
#include <pmb8876_usart.h>
#include <pasic.h>
#include <accessory.h>

class DSubscription : public DBase {
public:
	TDfc* iDfc;
	TUint iNextChange;
	DSubscription* iNext;
};

static DSubscription* TheSubscribers;
const TUint KHistorySize = 32;
static TAccessoryPortState TheHistory[KHistorySize];
static TUint TheChange;

EXPORT_C TAccessoryPortState AccessoryPort::State() {
	NKern::Lock();
	TAccessoryPortState state = TheHistory[TheChange % KHistorySize];
	NKern::Unlock();
	return state;
}

EXPORT_C TInt AccessoryPort::NextChange(TDfc& aDfc, TAccessoryPortState& aState) {
	NKern::Lock();
	TInt result = KErrNotFound;
	for (DSubscription* sub = TheSubscribers; sub; sub = sub->iNext) {
		if (sub->iDfc != &aDfc)
			continue;
		TUint pending = TheChange + 1 - sub->iNextChange;
		if (!pending)
			break;
		if (pending > KHistorySize) {
			sub->iNextChange = TheChange;
			result = KErrOverflow;
		} else {
			result = KErrNone;
		}
		aState = TheHistory[sub->iNextChange++ % KHistorySize];
		break;
	}
	NKern::Unlock();
	return result;
}

EXPORT_C TInt AccessoryPort::Subscribe(TDfc& aDfc) {
	DSubscription* entry = new DSubscription;
	if (!entry)
		return KErrNoMemory;
	entry->iDfc = &aDfc;
	NKern::Lock();
	for (DSubscription* sub = TheSubscribers; sub; sub = sub->iNext) {
		if (sub->iDfc == &aDfc) {
			NKern::Unlock();
			delete entry;
			return KErrAlreadyExists;
		}
	}
	entry->iNextChange = TheChange;
	entry->iNext = TheSubscribers;
	TheSubscribers = entry;
	aDfc.DoEnque();
	NKern::Unlock();
	return KErrNone;
}

EXPORT_C void AccessoryPort::Unsubscribe(TDfc& aDfc) {
	NKern::Lock();
	DSubscription** link = &TheSubscribers;
	while (*link && (*link)->iDfc != &aDfc)
		link = &(*link)->iNext;
	DSubscription* entry = *link;
	if (entry) {
		*link = entry->iNext;
		aDfc.Cancel();
	}
	NKern::Unlock();
	delete entry;
}

static void Publish(TWiredAccessory aAccessory, TBool aButtonDown, TBool aChargerPresent) {
	NKern::Lock();
	TAccessoryPortState& state = TheHistory[++TheChange % KHistorySize];
	state.iAccessory = aAccessory;
	state.iButtonDown = aButtonDown;
	state.iChargerPresent = aChargerPresent;
	for (DSubscription* sub = TheSubscribers; sub; sub = sub->iNext)
		sub->iDfc->DoEnque();
	NKern::Unlock();
}

const TInt KRx = GPIO_USART0_RXD;
const TUint KRxMask = 8;
const TInt KTx = GPIO_USART0_TXD;
const TInt KRts = GPIO_USART0_CTS;
const TInt KCts = GPIO_USART0_RTS;
const TInt KDcd = GPIO_DSPOUT0;
const TUint32 KInput = GPIO_PS_MANUAL | GPIO_ENAQ_TRISTATE;
const TUint32 KLow = GPIO_PS_MANUAL | GPIO_DIR_OUT;
const TUint32 KHigh = KLow | GPIO_DATA_HIGH;

enum TPhyWasType {
	EUnknown = 3,
	EMono = 4,
	EStereo = 5,
	ESerial = 6,
	EBootBox = 7,
	ESerialRx = 8,
	EUsbPowered = 9,
	EUsbUnpowered = 10,
	EUsbNc = 11,
	ETty = 15,
	EMusic = 19,
	ECheckRx = 23,
	EAtc = 24
};

// EL71 v45 DataCableController selects DCA-100/510 after RX qualification, not by signature alone.
static const char* AccessoryName(TInt aType) {
	switch (aType) {
		case EMono: return "Headset mono (HHS-100/110)";
		case EStereo: return "Headset stereo (HHS-150)";
		case ESerial: return "Data Cable (DCA-510)";
		case EBootBox:
		case ESerialRx: return "Boot-Box";
		case EUsbPowered: return "USB Cable (DCA-140)";
		case EUsbUnpowered: return "USB Cable (DCA-140 HUB down)";
		case EUsbNc: return "USB Cable (DCA-140 no HUB)";
		case ETty: return "TTY";
		case EMusic: return "Music Cable (IHM-100)";
		case ECheckRx: return "Data Cable (DCA-100)";
		case EAtc: return "ATC-Device";
		default: return "unknown device";
	}
}

static TInt Decode(TUint aCode, TBool aUsbPresent) {
	switch (aCode) {
		case 0x11: return 18;
		case 0x13:
		case 0x57: return EStereo;
		case 0x19: return 17;
		case 0x1B:
		case 0x5F: return EMono;
		case 0x44:
		case 0xCC:
		case 0xDD: return ECheckRx;
		case 0x46: return 20;
		case 0x4C: return EUsbNc;
		case 0x4E: return 21;
		case 0x51: return ETty;
		case 0x5B: return EMusic;
		case 0x5D: return aUsbPresent ? EUsbPowered : EUsbUnpowered;
		case 0x5E: return 27;
		case 0x88: return EBootBox;
		case 0x99: return ESerialRx;
		case 0xC8:
		case 0xD9:
		case 0xEA:
		case 0xFB: return 12;
		case 0xEE: return EAtc;
		case 0xFF: return 25;
		default: return EUnknown;
	}
}

static TBool High(TInt aPin) {
	return (GPIO_PIN(aPin) & GPIO_DATA) != 0;
}

static TUint Sample(TBool aRxHigh) {
	TUint bits = High(KRts) ? 0 : 1;
	if (High(KCts))
		bits |= 2;
	if (!High(KDcd))
		bits |= 4;
	if (aRxHigh || High(KRx))
		bits |= KRxMask;
	return bits;
}

class DPhyWas : public DBase {
public:
	DPhyWas(TDfcQue* aQueue);
	TInt Start();
private:
	enum TPhase { EIdle, EReadPower, ESettle, ESampleHigh, ESampleLow, EReleaseRx, ESampleRx, EWaitPower, EConnected };
	static void CaptureIsr(TAny* aSelf);
	static void PowerIsr(TAny* aSelf);
	static void PowerChanged(TAny* aSelf);
	static void CheckBreak(TAny* aSelf);
	static void CheckButton(TAny* aSelf);
	void Disconnect();
	static void RxIsr(TAny* aSelf);
	static void Edge(TAny* aSelf);
	static void Timeout(TAny* aSelf);
	void Wait(TPhase aPhase, TInt aMs);
	void WatchRx();
	void Scan();
	void Advance();
	void Connect(TInt aType);
	TDfc iEdge;
	TDfc iTimeout;
	TDfc iPower;
	TDfc iBreak;
	TDfc iButton;
	NTimer iPowerRetry;
	TInt iRxSamples;
	TBool iButtonDown;
	TBool iButtonSample;
	TBool iHeadset;
	NTimer iTimer;
	volatile TPhase iPhase;
	volatile TBool iRxHigh;
	TBool iUsbPresent;
	TBool iChargerPresent;
	TUint iCode;
	TUint iMask;
	TUint iExpected;
};

DPhyWas::DPhyWas(TDfcQue* aQueue)
	: iEdge(Edge, this, aQueue, 1), iTimeout(Timeout, this, aQueue, 1),
	  iPower(PowerChanged, this, aQueue, 2), iBreak(CheckBreak, this, aQueue, 1), iButton(CheckButton, this, aQueue, 1) {
}

static void DisableCapture() {
	CAPCOM_CC2_SRC(KHwBaseCapcom1) = MOD_SRC_CLRR;
	CAPCOM_CC6_SRC(KHwBaseCapcom0) = MOD_SRC_CLRR;
	CAPCOM_CC6_SRC(KHwBaseCapcom1) = MOD_SRC_CLRR;
}

TInt DPhyWas::Start() {
	TInt r = GPIO::BindInterrupt(KRx, RxIsr, this);
	if (r != KErrNone)
		return r;
	CAPCOM_CLC(KHwBaseCapcom0) = MOD_CLC_SPEN | (1 << MOD_CLC_RMC_SHIFT);
	CAPCOM_CLC(KHwBaseCapcom1) = MOD_CLC_SPEN | (1 << MOD_CLC_RMC_SHIFT);
	DisableCapture();
	struct TSource {
		TInt iIrq;
		void (*iHandler)(TAny*);
	};
	const TSource sources[] = {
		{VIC_CAPCOM1_CC2_IRQ, CaptureIsr},
		{VIC_CAPCOM0_CC6_IRQ, CaptureIsr},
		{VIC_CAPCOM1_CC6_IRQ, CaptureIsr},
		{VIC_SCU_PM_INT_IRQ, PowerIsr}
	};
	TInt bound = 0;
	while (bound < TInt(sizeof(sources) / sizeof(sources[0]))) {
		TInt irq = sources[bound].iIrq;
		r = Interrupt::Bind(irq, sources[bound].iHandler, this);
		if (r != KErrNone)
			break;
		++bound;
		r = Interrupt::Enable(irq);
		if (r != KErrNone)
			break;
	}
	if (r == KErrNone)
		r = Pmb8876Usart::BindBreak(iBreak);
	if (r != KErrNone) {
		while (bound)
			Interrupt::Unbind(sources[--bound].iIrq);
		GPIO::UnbindInterrupt(KRx);
		return r;
	}
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&SCU_EXTI_EDGE), SCU_EXTI_EDGE_PM_INT, SCU_EXTI_EDGE_PM_INT_RISING);
	SCU_PM_INT_SRC = MOD_SRC_CLRR | MOD_SRC_SRE;
	iPower.Enque();
	iEdge.Enque();
	return KErrNone;
}

void DPhyWas::CaptureIsr(TAny* aSelf) {
	DisableCapture();
	static_cast<DPhyWas*>(aSelf)->iEdge.Add();
}

void DPhyWas::PowerIsr(TAny* aSelf) {
	SCU_PM_INT_SRC = MOD_SRC_CLRR | MOD_SRC_SRE;
	static_cast<DPhyWas*>(aSelf)->iPower.Add();
}

void DPhyWas::PowerChanged(TAny* aSelf) {
	DPhyWas& self = *static_cast<DPhyWas*>(aSelf);
	TBool present;
	TBool charger;
	self.iPowerRetry.Cancel();
	if (Pasic::ReadUsbPresent(present) != KErrNone || Pasic::ReadChargerPresent(charger) != KErrNone) {
		self.iPowerRetry.OneShot(NKern::TimerTicks(10), self.iPower);
		return;
	}
	if (self.iChargerPresent != charger) {
		self.iChargerPresent = charger;
		TAccessoryPortState current = AccessoryPort::State();
		Publish(current.iAccessory, current.iButtonDown, charger);
		// A pending charger IRQ holds PM_INT high across a concurrent VBUS edge.
		if (Pasic::ReadUsbPresent(present) != KErrNone) {
			self.iPowerRetry.OneShot(NKern::TimerTicks(10), self.iPower);
			return;
		}
	}
	if (self.iUsbPresent == present)
		return;
	self.iUsbPresent = present;
	if (self.iPhase == ESettle)
		Kern::Printf("VBUS changed during settling %d", present);
	if (self.iPhase == EConnected) {
		self.Disconnect();
	} else if (!present || self.iPhase == EIdle) {
		self.Scan();
	}
}

void DPhyWas::CheckBreak(TAny* aSelf) {
	DPhyWas& self = *static_cast<DPhyWas*>(aSelf);
	if (self.iPhase != EConnected)
		return;
	self.iTimer.Cancel();
	self.iTimeout.Cancel();
	self.iRxSamples = 3;
	self.iRxHigh = EFalse;
	self.Wait(EConnected, 15);
}

void DPhyWas::CheckButton(TAny* aSelf) {
	DPhyWas& self = *static_cast<DPhyWas*>(aSelf);
	TBool down = !High(KDcd);
	if (down == self.iButtonSample && down != self.iButtonDown) {
		self.iButtonDown = down;
		Publish(AccessoryPort::State().iAccessory, down, self.iChargerPresent);
		Kern::Printf("PhyWAS button %d", down);
	}
}

void DPhyWas::RxIsr(TAny* aSelf) {
	DPhyWas& self = *static_cast<DPhyWas*>(aSelf);
	self.iRxHigh = ETrue;
	if (self.iPhase == EIdle)
		self.iEdge.Add();
}

static void ArmCapture(TUint aMask) {
	if (aMask & 1)
		CAPCOM_CC2_SRC(KHwBaseCapcom1) = MOD_SRC_CLRR | MOD_SRC_SRE;
	if (aMask & 2)
		CAPCOM_CC6_SRC(KHwBaseCapcom0) = MOD_SRC_CLRR | MOD_SRC_SRE;
	if (aMask & 4)
		CAPCOM_CC6_SRC(KHwBaseCapcom1) = MOD_SRC_CLRR | MOD_SRC_SRE;
}

void DPhyWas::Edge(TAny* aSelf) {
	DPhyWas& self = *static_cast<DPhyWas*>(aSelf);
	if (self.iPhase == EIdle) {
		self.Scan();
		return;
	}
	if (self.iPhase != EConnected)
		return;
	ArmCapture(self.iHeadset ? 5 : self.iMask);
	if ((Sample(EFalse) & self.iMask) != self.iExpected) {
		self.Disconnect();
	} else if (self.iHeadset) {
		self.iButtonSample = !High(KDcd);
		self.iTimer.Cancel();
		self.iButton.Cancel();
		self.iTimer.OneShot(NKern::TimerTicks(50), self.iButton);
	}
}

void DPhyWas::Disconnect() {
	Kern::Printf("PhyWAS disconnected");
	Publish(EWiredNone, EFalse, iChargerPresent);
	Scan();
}

void DPhyWas::Scan() {
	iTimer.Cancel();
	iTimeout.Cancel();
	iButton.Cancel();
	Pmb8876Usart::EnableBreak(EFalse);
	iBreak.Cancel();
	DisableCapture();
	GPIO::DisableInterrupt(KRx);
	iPhase = EIdle;
	GPIO_PIN(GPIO_T_OUT10) = KHigh;
	GPIO_PIN(KTx) = KHigh | GPIO_ENAQ_TRISTATE;
	GPIO_PIN(KRx) = GPIO_IS_ALT3;
	GPIO_PIN(KRts) = GPIO_IS_ALT2;
	GPIO_PIN(KCts) = GPIO_IS_ALT2;
	GPIO_PIN(KDcd) = GPIO_IS_ALT2;
	CAPCOM_CCM0(KHwBaseCapcom1) = CAPCOM_CCM0_MOD2_FALLING_EDGE;
	CAPCOM_CCM1(KHwBaseCapcom0) = CAPCOM_CCM1_MOD6_RISING_EDGE;
	CAPCOM_CCM1(KHwBaseCapcom1) = CAPCOM_CCM1_MOD6_FALLING_EDGE;
	GPIO::SetInterruptTrigger(KRx, GPIO::EEdgeRising);
	ArmCapture(7);
	GPIO::ClearInterrupt(KRx);
	GPIO::EnableInterrupt(KRx);
	if (!Sample(EFalse))
		return;
	DisableCapture();
	GPIO::DisableInterrupt(KRx);
	GPIO_PIN(KTx) = KHigh;
	Wait(EReadPower, 100);
}

void DPhyWas::Wait(TPhase aPhase, TInt aMs) {
	iPhase = aPhase;
	iTimer.OneShot(NKern::TimerTicks(aMs), iTimeout);
}

void DPhyWas::WatchRx() {
	GPIO::ClearInterrupt(KRx);
	iRxHigh = High(KRx);
	GPIO::EnableInterrupt(KRx);
}

void DPhyWas::Timeout(TAny* aSelf) {
	static_cast<DPhyWas*>(aSelf)->Advance();
}

void DPhyWas::Advance() {
	GPIO::DisableInterrupt(KRx);
	switch (iPhase) {
		case EReadPower:
			if (Pasic::ReadUsbPresent(iUsbPresent) != KErrNone) {
				Scan();
				return;
			}
			Wait(ESettle, 100);
			Kern::Printf("Accessory settling VBUS %d", iUsbPresent);
			break;
		case ESettle:
			WatchRx();
			Wait(ESampleHigh, 10);
			break;
		case ESampleHigh:
			iCode = Sample(iRxHigh);
			GPIO_PIN(KTx) = KLow;
			Kern::NanoWait(100000);
			WatchRx();
			Wait(ESampleLow, 10);
			break;
		case ESampleLow: {
			iCode |= Sample(iRxHigh) << 4;
			TInt type = Decode(iCode, iUsbPresent);
			if (type == EUnknown) {
				Scan();
				return;
			}
			if (type != ECheckRx) {
				Connect(type);
				return;
			}
			GPIO_PIN(KRx) = KInput;
			GPIO_PIN(KRx) = KLow;
			Wait(EReleaseRx, 20);
			break;
		}
		case EReleaseRx:
			GPIO_PIN(KRx) = KInput;
			GPIO_PIN(KRx) = GPIO_IS_ALT3;
			WatchRx();
			Wait(ESampleRx, 10);
			break;
		case ESampleRx:
			if (iRxHigh || High(KRx)) {
				Connect(ESerial);
			} else {
				Wait(EWaitPower, 100);
			}
			break;
		case EConnected:
			if (High(KRx))
				iRxHigh = ETrue;
			if (--iRxSamples) {
				Wait(EConnected, 9);
			} else if (!iRxHigh) {
				Disconnect();
			}
			break;
		case EWaitPower:
			Connect(ECheckRx);
			break;
		default:
			break;
	}
}

void DPhyWas::Connect(TInt aType) {
	GPIO_PIN(KTx) = KHigh;
	GPIO_PIN(KDcd) = KInput;
	GPIO_PIN(KCts) = KInput;
	GPIO_PIN(KRts) = KInput;
	GPIO_PIN(KRx) = KInput;
	GPIO_PIN(KTx) = GPIO_PS_MANUAL;

	TWiredAccessory accessory = EWiredOther;
	iHeadset = aType == EMono || aType == EStereo;
	iMask = 1;
	switch (aType) {
		case EMono:
		case EStereo:
			accessory = aType == EMono ? EWiredMono : EWiredStereo;
			iButtonDown = (iCode & 4) != 0;
			GPIO_PIN(KDcd) = GPIO_IS_ALT2;
			break;
		case EMusic:
			accessory = EWiredMusic;
			break;
		case ETty:
			accessory = EWiredTty;
			break;
		case EUsbPowered:
		case EUsbUnpowered:
		case EUsbNc:
			accessory = aType == EUsbPowered ? EWiredUsbPowered : EWiredUsb;
			if (aType == EUsbPowered)
				GPIO_PIN(GPIO_T_OUT10) = KLow;
			iMask = aType == EUsbPowered ? 4 : 5;
			break;
		case ESerial:
		case ECheckRx:
			accessory = EWiredSerial;
			GPIO_PIN(KRts) = GPIO_IS_ALT0 | GPIO_DATA_HIGH;
			GPIO_PIN(KCts) = GPIO_OS_ALT0 | GPIO_DATA_HIGH;
			GPIO_PIN(KDcd) = KHigh | GPIO_OS_ALT0 | GPIO_PDPU_PULLDOWN;
			iMask = KRxMask;
			break;
		case EBootBox:
		case ESerialRx:
			iMask = KRxMask;
			break;
		case EAtc:
			GPIO_PIN(KCts) = GPIO_IS_ALT2;
			GPIO_PIN(KRts) = GPIO_IS_ALT2 | GPIO_DATA_HIGH;
			iMask = 4;
			break;
		default:
			Scan();
			return;
	}
	if (iMask == KRxMask || aType == EAtc) {
		GPIO_PIN(KRx) = GPIO_IS_ALT0 | GPIO_DATA_HIGH;
		GPIO_PIN(KTx) = GPIO_OS_ALT0 | GPIO_DATA_HIGH;
		Pmb8876Usart::EnableBreak(ETrue);
	}
	if (iMask & 1)
		GPIO_PIN(KRts) = GPIO_IS_ALT2;
	if (iMask & 4)
		GPIO_PIN(KDcd) = GPIO_IS_ALT2;
	iExpected = iCode & iMask;
	iPhase = EConnected;
	CAPCOM_CCM0(KHwBaseCapcom1) = (iExpected & 1) ? CAPCOM_CCM0_MOD2_RISING_EDGE : CAPCOM_CCM0_MOD2_FALLING_EDGE;
	CAPCOM_CCM1(KHwBaseCapcom1) = iHeadset ? CAPCOM_CCM1_MOD6_BOTH_EDGES : CAPCOM_CCM1_MOD6_RISING_EDGE;
	ArmCapture(iHeadset ? 5 : iMask);
	if ((Sample(EFalse) & iMask) != iExpected) {
		Scan();
		return;
	}
	Kern::Printf("PhyWAS %s (code %02x, type %d)", AccessoryName(aType), iCode, aType);
	Publish(accessory, iHeadset && iButtonDown, iChargerPresent);
}

DECLARE_STANDARD_EXTENSION() {
	_LIT(KThreadName, "PhyWas");
	TDynamicDfcQue* queue;
	TInt r = Kern::DynamicDfcQCreate(queue, 27, KThreadName);
	if (r != KErrNone)
		return r;
	DPhyWas* detector = new DPhyWas(queue);
	r = detector ? detector->Start() : KErrNoMemory;
	if (r != KErrNone) {
		delete detector;
		queue->Destroy();
	}
	return r;
}
