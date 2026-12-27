#include <kernel/kern_priv.h>
#include <assp.h>
#include <drivers/usbc.h>
#include <pmb8876.h>
#include <pmb8876_clock_client.h>
#include <pmb8876_usb.h>

const TInt KQueuePriority = 27;
const TInt KServiceDfcPriority = 2;
const TInt KBusDfcPriority = 1;
_LIT(KQueueName, "Usb");
_LIT(KBusLockName, "UsbBus");

const TUint16 KVendorId = 0x1209;
const TUint16 KProductId = 0x0001;
const TUint16 KDeviceRelease = 0x0100;
const TUint16 KEnglishUs = 0x0409;

const TInt KEp0OutSlot = 0;
const TInt KEp0InSlot = 1;
const TInt KSetupSize = 8;
const TInt KEp0PacketSize = 64;
const TInt KLastEndpoint = 10;
const TInt KMaxPacketSize = 64;

// The buffer RAM holds one 512-byte area per endpoint. EP_FIFO_START counts in units of 32 bytes.
const TUint KFifoAreaUnits = 512 / 32;
const TUint32 KFifo64Bytes = 2 << USB_EP_FIFO_SIZE_SIZE_SHIFT;
const TUint32 KFifo512Bytes = 5 << USB_EP_FIFO_SIZE_SIZE_SHIFT;

// EP_CONTROL bit 2 has no known name. EP0 OUT and bulk IN do not work without it (BSP unit/usb).
const TUint32 KControlRequired = BIT(2);

const TUint32 KAllEvents = 0xFF;
const TUint32 KBusEvents = USB_EVENT_INT_ENABLE_RESET | USB_EVENT_INT_ENABLE_SETUP | USB_EVENT_INT_ENABLE_SUSPEND |
	USB_EVENT_INT_ENABLE_RESUME | USB_EVENT_INT_ENABLE_EP_DONE_LOW | USB_EVENT_INT_ENABLE_EP_DONE_HIGH;
const TUint32 KGlobalEvents = USB_GLOBAL_INT_ENABLE_EP0_OUT | USB_GLOBAL_INT_ENABLE_EP0_IN |
	USB_GLOBAL_INT_ENABLE_EVENT | USB_GLOBAL_INT_ENABLE_EP_READY_LOW | USB_GLOBAL_INT_ENABLE_EP_READY_HIGH;

const TUint KInSizes = KUsbEpSize8 | KUsbEpSize16 | KUsbEpSize32 | KUsbEpSize64;
const TUint KInTypes = KUsbEpTypeBulk | KUsbEpTypeInterrupt | KUsbEpDirIn;

// Every endpoint has an OUT and an IN entry. The odd endpoints are IN only and the even ones are OUT only.
#define NO_ENDPOINT		{ KUsbEpNotAvailable, KUsbEpNotAvailable }
#define IN_AND_OUT_PAIR	NO_ENDPOINT, { KInSizes, KInTypes }, { KUsbEpSize64, KUsbEpTypeBulk | KUsbEpDirOut }, NO_ENDPOINT
static const TUsbcEndpointCaps KEndpointCaps[] = {
	{ KUsbEpSize64, KUsbEpTypeControl | KUsbEpDirOut },
	{ KUsbEpSize64, KUsbEpTypeControl | KUsbEpDirIn },
	IN_AND_OUT_PAIR, IN_AND_OUT_PAIR, IN_AND_OUT_PAIR, IN_AND_OUT_PAIR, IN_AND_OUT_PAIR
};
const TInt KEndpointCapsCount = sizeof(KEndpointCaps) / sizeof(KEndpointCaps[0]);
__ASSERT_COMPILE(KEndpointCapsCount == 2 * (KLastEndpoint + 1));

struct TDataTransfer {
	TUsbcRequestCallback* iRequest;
	TInt iLoaded;
	TBool iEndsWithShortPacket;
};

struct TEp0Write {
	TBool iActive;
	const TUint8* iData;
	TInt iLength;
	TInt iLoaded;
	TBool iZlpLeft;
};

class DPmb8876Usb : public DUsbClientController {
public:
	DPmb8876Usb(TDfcQue* aQueue);
	virtual ~DPmb8876Usb();
	TInt Create();
	virtual TInt SignalRemoteWakeup();
	virtual void DumpRegisters();
	virtual TDfcQue* DfcQ(TInt aUnit);
private:
	virtual TInt SetDeviceAddress(TInt aAddress);
	virtual TInt ConfigureEndpoint(TInt aRealEndpoint, const TUsbcEndpointInfo& aInfo);
	virtual TInt DeConfigureEndpoint(TInt aRealEndpoint);
	virtual TInt AllocateEndpointResource(TInt aRealEndpoint, TUsbcEndpointResource aResource);
	virtual TInt DeAllocateEndpointResource(TInt aRealEndpoint, TUsbcEndpointResource aResource);
	virtual TBool QueryEndpointResource(TInt aRealEndpoint, TUsbcEndpointResource aResource) const;
	virtual TInt SetupEndpointRead(TInt aRealEndpoint, TUsbcRequestCallback& aRequest);
	virtual TInt SetupEndpointWrite(TInt aRealEndpoint, TUsbcRequestCallback& aRequest);
	virtual TInt CancelEndpointRead(TInt aRealEndpoint);
	virtual TInt CancelEndpointWrite(TInt aRealEndpoint);
	virtual TInt SetupEndpointZeroRead();
	virtual TInt SetupEndpointZeroWrite(const TUint8* aData, TInt aLength, TBool aZlpRequired);
	virtual TInt SendEp0ZeroByteStatusPacket();
	virtual TInt StallEndpoint(TInt aRealEndpoint);
	virtual TInt ClearStallEndpoint(TInt aRealEndpoint);
	virtual TInt EndpointStallStatus(TInt aRealEndpoint) const;
	virtual TInt EndpointErrorStatus(TInt aRealEndpoint) const;
	virtual TInt ResetDataToggle(TInt aRealEndpoint);
	virtual TInt SynchFrameNumber() const;
	virtual void SetSynchFrameNumber(TInt aFrameNumber);
	virtual TInt StartUdc();
	virtual TInt StopUdc();
	virtual TInt UdcConnect();
	virtual TInt UdcDisconnect();
	virtual TBool UsbConnectionStatus() const;
	virtual TBool UsbPowerStatus() const;
	virtual TBool DeviceSelfPowered() const;
	virtual const TUsbcEndpointCaps* DeviceEndpointCaps() const;
	virtual TInt DeviceTotalEndpoints() const;
	virtual TBool SoftConnectCaps() const;
	virtual TBool DeviceStateChangeCaps() const;
	virtual TBool PowerDownWhenActive() const;
	virtual TInt PowerDown();
	virtual TInt PowerUp();
	virtual void Suspend();
	virtual void Resume();
	virtual void Reset();
	virtual void Ep0ReadSetupPktProceed();
	virtual void Ep0ReceiveProceed();
private:
	static void Isr(TAny* aSelf);
	static void Service(TAny* aSelf);
	static void BusRequested(TAny* aSelf);
	static void CableChanged(TAny* aSelf);
	void HandleEvents();
	void HandleEndpoints();
	void UpdateSuspend();
	void RequestConnection(TBool aConnected);
	void UpdateBus();
	void Attach();
	void Detach();
	void ReceiveSetup();
	void ReceiveEp0Data();
	void PassEp0Packet(TInt aSize);
	void ReleaseEp0();
	void SendEp0Packet();
	void Ep0PacketSent();
	void FinishEp0Write(TInt aError);
	void LoadData(TInt aEndpoint);
	void DataSent(TInt aEndpoint, TBool aDone);
	void DataReceived(TInt aEndpoint);
	void StartTransfer(TInt aEndpoint, TUsbcRequestCallback& aRequest);
	void DropTransfer(TInt aEndpoint);
	void CompleteTransfer(TInt aEndpoint, TInt aError);
private:
	TDfcQue* iQueue;
	TDfc iService;
	TDfc iBus;
	TDfc iCable;
	DMutex* iBusLock;
	RPmb8876Clock iClock;
	TBool iInterruptBound;
	TBool iRunning;
	TBool iConnected;
	TBool iCablePowered;
	TBool iPoweredDown;
	TBool iAttached;
	TBool iSuspended;
	TBool iAddressPending;
	TInt iAddress;
	TBool iEp0StatusIn;
	TEp0Write iEp0Write;
	TDataTransfer iTransfers[KLastEndpoint + 1];
};

static TBool IsIn(TInt aEndpoint) {
	return aEndpoint & 1;
}

static TInt RealEndpointToSlot(TInt aRealEndpoint) {
	return aRealEndpoint <= KEp0_In ? aRealEndpoint : (aRealEndpoint >> 1) + 1;
}

static void SetEndpointBit(volatile TUint32& aLow, volatile TUint32& aHigh, TInt aEndpoint, TBool aOn) {
	volatile TUint32& bank = aEndpoint < 8 ? aLow : aHigh;
	TUint32 bit = BIT(aEndpoint % 8);
	AsspRegister::Modify32(reinterpret_cast<TLinAddr>(&bank), aOn ? 0 : bit, aOn ? bit : 0);
}

static void EnableEndpoint(TInt aEndpoint, TBool aOn) {
	SetEndpointBit(USB_EP_ENABLE_LOW, USB_EP_ENABLE_HIGH, aEndpoint, aOn);
}

static void EnableEndpointEvents(TInt aEndpoint, TBool aOn) {
	SetEndpointBit(USB_EP_READY_INT_ENABLE_LOW, USB_EP_READY_INT_ENABLE_HIGH, aEndpoint, aOn);
	SetEndpointBit(USB_EP_DONE_INT_ENABLE_LOW, USB_EP_DONE_INT_ENABLE_HIGH, aEndpoint, aOn);
}

static TUint GetReadyEndpoints() {
	return USB_EP_READY_INT_STATUS_LOW | (USB_EP_READY_INT_STATUS_HIGH << 8);
}

static TUint GetDoneEndpoints() {
	return USB_EP_DONE_INT_STATUS_LOW | (USB_EP_DONE_INT_STATUS_HIGH << 8);
}

static void ClearEndpointEvents(TUint aReady, TUint aDone) {
	USB_EP_READY_INT_STATUS_LOW = aReady & 0xFF;
	USB_EP_READY_INT_STATUS_HIGH = aReady >> 8;
	USB_EP_DONE_INT_STATUS_LOW = aDone & 0xFF;
	USB_EP_DONE_INT_STATUS_HIGH = aDone >> 8;
}

// The received bytes of an OUT slot or the free bytes of an IN slot.
static TInt GetByteCount(TInt aSlot) {
	return USB_EP_COUNT_LOW(aSlot) | ((USB_EP_COUNT_HIGH(aSlot) & USB_EP_COUNT_HIGH_VALUE) << 8);
}

static void ReadFifo(TInt aSlot, TUint8* aData, TInt aSize) {
	for (TInt i = 0; i < aSize; ++i)
		aData[i] = USB_EP_DATA(aSlot);
}

static void WriteFifo(TInt aSlot, const TUint8* aData, TInt aSize) {
	for (TInt i = 0; i < aSize; ++i)
		USB_EP_DATA(aSlot) = aData[i];
}

static TBool IsSetupPending() {
	return (USB_EVENT_INT_STATUS & USB_EVENT_INT_STATUS_SETUP) != 0;
}

static void ArmData(TInt aEndpoint) {
	TInt slot = aEndpoint + 1;
	TUint32 direction = IsIn(aEndpoint) ? USB_EP_CONTROL_IN_ENABLE | KControlRequired : USB_EP_CONTROL_OUT_ENABLE;
	USB_EP_CONFIG(slot) |= USB_EP_CONFIG_NAK;
	USB_EP_CONTROL(slot) = direction | USB_EP_CONTROL_FLUSH | USB_EP_CONTROL_ARM;
	ClearEndpointEvents(BIT(aEndpoint), BIT(aEndpoint));
}

static void ArmEp0Out() {
	USB_EP_CONTROL(KEp0OutSlot) |= USB_EP_CONTROL_FLUSH;
	USB_EP_CONFIG(KEp0OutSlot) &= ~(USB_EP_CONFIG_NAK | USB_EP_CONFIG_STALL | USB_EP_CONFIG_ZLP);
}

static void RestartEp0() {
	ArmEp0Out();
	USB_EP_CONTROL(KEp0InSlot) = USB_EP_CONTROL_IN_ENABLE | USB_EP_CONTROL_FLUSH;
	USB_EP_CONFIG(KEp0InSlot) &= ~(USB_EP_CONFIG_ZLP | USB_EP_CONFIG_STALL);
}

DPmb8876Usb::DPmb8876Usb(TDfcQue* aQueue)
	: iQueue(aQueue), iService(Service, this, aQueue, KServiceDfcPriority),
	  iBus(BusRequested, this, aQueue, KBusDfcPriority), iCable(CableChanged, this, aQueue, KBusDfcPriority) {
	iPowerUpDfc.SetDfcQ(aQueue);
	iPowerDownDfc.SetDfcQ(aQueue);
}

DPmb8876Usb::~DPmb8876Usb() {
	UsbBoardUnsubscribeCable(iCable);
	if (iInterruptBound)
		Interrupt::Unbind(VIC_USB_IRQ);
	iBus.Cancel();
	if (iBusLock)
		iBusLock->Close(NULL);
	iClock.Close();
}

TInt DPmb8876Usb::Create() {
	TInt r = Kern::MutexCreate(iBusLock, KBusLockName, KMutexOrdGeneral1);
	if (r != KErrNone)
		return r;
	r = iClock.Open(EClkUsb);
	if (r != KErrNone)
		return r;

	TUsbcDeviceDescriptor* device = TUsbcDeviceDescriptor::New(0, 0, 0, KEp0PacketSize, KVendorId, KProductId,
		KDeviceRelease, 1);
	TUsbcConfigDescriptor* config = TUsbcConfigDescriptor::New(1, ETrue, EFalse, 0);
	TUsbcLangIdDescriptor* language = TUsbcLangIdDescriptor::New(KEnglishUs);
	if (!device || !config || !language) {
		delete device;
		delete config;
		delete language;
		return KErrNoMemory;
	}
	if (!InitialiseBaseClass(device, config, language))
		return KErrNoMemory;

	r = Interrupt::Bind(VIC_USB_IRQ, Isr, this);
	if (r < 0)
		return r;
	iInterruptBound = ETrue;
	r = UsbBoardSubscribeCable(iCable);
	if (r != KErrNone)
		return r;
	RegisterUdc(0);
	return KErrNone;
}

TDfcQue* DPmb8876Usb::DfcQ(TInt _unit) {
	return iQueue;
}

TInt DPmb8876Usb::SignalRemoteWakeup() {
	return KErrNotSupported;
}

void DPmb8876Usb::DumpRegisters() {
	if (!iRunning) {
		Kern::Printf("USB is off");
		return;
	}
	Kern::Printf("USB control %02x cfg %02x address %02x phy %02x", USB_CONTROL, USB_CFG, USB_DEVICE_ADDRESS,
		USB_PHY_CONTROL);
	Kern::Printf("USB global %02x/%02x event %02x/%02x", USB_GLOBAL_INT_STATUS, USB_GLOBAL_INT_ENABLE,
		USB_EVENT_INT_STATUS, USB_EVENT_INT_ENABLE);
	for (TInt slot = 0; slot <= KLastEndpoint + 1; ++slot) {
		Kern::Printf("USB slot %d config %02x control %02x count %02x%02x", slot, USB_EP_CONFIG(slot),
			USB_EP_CONTROL(slot), USB_EP_COUNT_HIGH(slot), USB_EP_COUNT_LOW(slot));
	}
}

TInt DPmb8876Usb::StartUdc() {
	if (iRunning)
		return KErrNone;
	TInt r = UsbBoardSetTransceiverPower(ETrue);
	if (r != KErrNone)
		return r;
	r = iClock.Enable();
	if (r != KErrNone) {
		UsbBoardSetTransceiverPower(EFalse);
		return r;
	}

	TLinAddr resetRequest = reinterpret_cast<TLinAddr>(&SCU_RST_REQ);
	AsspRegister::Modify32(resetRequest, 0, SCU_RST_REQ_USB);
	AsspRegister::Modify32(resetRequest, SCU_RST_REQ_USB, 0);
	USB_CLC = 1 << MOD_CLC_RMC_SHIFT;
	USB_CONTROL = 0;
	USB_CFG = USB_CFG_DRIVE_ENABLE;
	USB_CONTROL = USB_CONTROL_ENABLE;
	USB_DEVICE_ADDRESS = USB_DEVICE_ADDRESS_ENABLE;
	USB_EVENT_INT_STATUS = KAllEvents;
	USB_GLOBAL_INT_STATUS = KAllEvents;
	USB_EVENT_INT_ENABLE = KBusEvents;
	USB_GLOBAL_INT_ENABLE = KGlobalEvents;

	iAddressPending = EFalse;
	iEp0StatusIn = EFalse;
	iRunning = ETrue;
	Interrupt::Enable(VIC_USB_IRQ);
	UpdateBus();
	return KErrNone;
}

TInt DPmb8876Usb::StopUdc() {
	if (!iRunning)
		return KErrNone;
	iRunning = EFalse;
	Interrupt::Disable(VIC_USB_IRQ);
	iService.Cancel();
	UpdateBus();
	memclr(iTransfers, sizeof(iTransfers));
	iEp0Write.iActive = EFalse;

	USB_CONTROL = 0;
	USB_CLC = MOD_CLC_DISR;
	iClock.Disable();
	return UsbBoardSetTransceiverPower(EFalse);
}

// The reconnect timer of the USB core calls this from an IDFC, where the I2C bus cannot be used.
void DPmb8876Usb::RequestConnection(TBool aConnected) {
	iConnected = aConnected;
	NKern::Lock();
	iBus.DoEnque();
	NKern::Unlock();
}

TInt DPmb8876Usb::UdcConnect() {
	RequestConnection(ETrue);
	return KErrNone;
}

TInt DPmb8876Usb::UdcDisconnect() {
	RequestConnection(EFalse);
	return KErrNone;
}

void DPmb8876Usb::BusRequested(TAny* aSelf) {
	static_cast<DPmb8876Usb*>(aSelf)->UpdateBus();
}

void DPmb8876Usb::CableChanged(TAny* aSelf) {
	DPmb8876Usb& self = *static_cast<DPmb8876Usb*>(aSelf);
	TBool powered = UsbBoardIsCablePowered();
	if (powered == self.iCablePowered)
		return;
	self.iCablePowered = powered;
	self.UpdateBus();
	self.DeviceEventNotification(powered ? EUsbEventCableInserted : EUsbEventCableRemoved);
}

void DPmb8876Usb::UpdateBus() {
	Kern::MutexWait(*iBusLock);
	TBool attached = iRunning && iConnected && iCablePowered && !iPoweredDown;
	if (attached && !iAttached) {
		Attach();
	} else if (!attached && iAttached) {
		Detach();
	}
	Kern::MutexSignal(*iBusLock);
}

void DPmb8876Usb::Attach() {
	TInt r = UsbBoardSetPullUp(ETrue);
	if (r != KErrNone) {
		Kern::Printf("USB: cannot switch the pull-up on: %d", r);
		return;
	}
	USB_EVENT_INT_STATUS = KAllEvents;
	iSuspended = EFalse;
	iAttached = ETrue;
	USB_CFG = USB_CFG_PHY_ENABLE | USB_CFG_DRIVE_ENABLE;
}

void DPmb8876Usb::Detach() {
	iAttached = EFalse;
	USB_CFG = USB_CFG_DRIVE_ENABLE;
	TInt r = UsbBoardSetPullUp(EFalse);
	if (r != KErrNone)
		Kern::Printf("USB: cannot switch the pull-up off: %d", r);
}

TBool DPmb8876Usb::UsbConnectionStatus() const {
	return iCablePowered;
}

TBool DPmb8876Usb::UsbPowerStatus() const {
	return iCablePowered;
}

TBool DPmb8876Usb::DeviceSelfPowered() const {
	return ETrue;
}

const TUsbcEndpointCaps* DPmb8876Usb::DeviceEndpointCaps() const {
	return KEndpointCaps;
}

TInt DPmb8876Usb::DeviceTotalEndpoints() const {
	return KEndpointCapsCount;
}

TBool DPmb8876Usb::SoftConnectCaps() const {
	return ETrue;
}

TBool DPmb8876Usb::DeviceStateChangeCaps() const {
	return ETrue;
}

TBool DPmb8876Usb::PowerDownWhenActive() const {
	return ETrue;
}

TInt DPmb8876Usb::PowerDown() {
	iPoweredDown = ETrue;
	UpdateBus();
	return KErrNone;
}

TInt DPmb8876Usb::PowerUp() {
	iPoweredDown = EFalse;
	UpdateBus();
	return KErrNone;
}

TInt DPmb8876Usb::AllocateEndpointResource(TInt _realEndpoint, TUsbcEndpointResource _resource) {
	return KErrNotSupported;
}

TInt DPmb8876Usb::DeAllocateEndpointResource(TInt _realEndpoint, TUsbcEndpointResource _resource) {
	return KErrNotSupported;
}

TBool DPmb8876Usb::QueryEndpointResource(TInt _realEndpoint, TUsbcEndpointResource _resource) const {
	return EFalse;
}

void DPmb8876Usb::Suspend() {
}

void DPmb8876Usb::Resume() {
}

void DPmb8876Usb::Reset() {
	iSuspended = EFalse;
	iAddressPending = EFalse;
	USB_DEVICE_ADDRESS = USB_DEVICE_ADDRESS_ENABLE;
	FinishEp0Write(KErrPrematureEnd);
	RestartEp0();
	ReleaseEp0();
}

TInt DPmb8876Usb::SynchFrameNumber() const {
	return KErrNotSupported;
}

void DPmb8876Usb::SetSynchFrameNumber(TInt _frameNumber) {
}

void DPmb8876Usb::Isr(TAny* aSelf) {
	Interrupt::Disable(VIC_USB_IRQ);
	static_cast<DPmb8876Usb*>(aSelf)->iService.Add();
}

void DPmb8876Usb::Service(TAny* aSelf) {
	DPmb8876Usb& self = *static_cast<DPmb8876Usb*>(aSelf);
	if (!self.iRunning)
		return;
	self.HandleEvents();
	Interrupt::Enable(VIC_USB_IRQ);
}

void DPmb8876Usb::HandleEvents() {
	TUint32 global = USB_GLOBAL_INT_STATUS & USB_GLOBAL_INT_ENABLE;
	USB_GLOBAL_INT_STATUS = global;
	TUint32 events = USB_EVENT_INT_STATUS & USB_EVENT_INT_ENABLE;
	USB_EVENT_INT_STATUS = events & ~USB_EVENT_INT_STATUS_SETUP;
	// The core takes its own disabled transceiver for a bus reset.
	if (!iAttached)
		return;

	if (events & USB_EVENT_INT_STATUS_RESET)
		DeviceEventNotification(EUsbEventReset);
	if (events & (USB_EVENT_INT_STATUS_SUSPEND | USB_EVENT_INT_STATUS_RESUME))
		UpdateSuspend();
	if (global & USB_GLOBAL_INT_STATUS_EP0_IN)
		Ep0PacketSent();
	if (events & USB_EVENT_INT_STATUS_SETUP) {
		ReceiveSetup();
	} else if (global & USB_GLOBAL_INT_STATUS_EP0_OUT) {
		ReceiveEp0Data();
	}
	HandleEndpoints();
}

void DPmb8876Usb::UpdateSuspend() {
	TBool suspended = (USB_PHY_CONTROL & USB_PHY_CONTROL_SUSPEND) != 0;
	if (suspended == iSuspended)
		return;
	iSuspended = suspended;
	DeviceEventNotification(suspended ? EUsbEventSuspend : EUsbEventResume);
}

void DPmb8876Usb::HandleEndpoints() {
	TUint ready = GetReadyEndpoints();
	TUint done = GetDoneEndpoints();
	for (TInt endpoint = 1; endpoint <= KLastEndpoint; ++endpoint) {
		TUint bit = BIT(endpoint);
		if (!((ready | done) & bit) || !iTransfers[endpoint].iRequest)
			continue;
		ClearEndpointEvents(ready & bit, done & bit);
		if (IsIn(endpoint)) {
			DataSent(endpoint, (done & bit) != 0);
		} else {
			DataReceived(endpoint);
		}
	}
}

TInt DPmb8876Usb::ConfigureEndpoint(TInt aRealEndpoint, const TUsbcEndpointInfo& aInfo) {
	if (!iRunning)
		return KErrNotReady;
	if (aInfo.iSize <= 0 || aInfo.iSize > KMaxPacketSize)
		return KErrArgument;
	TInt endpoint = aRealEndpoint >> 1;
	TBool usesLargeFifo = endpoint && IsIn(endpoint);
	EnableEndpoint(endpoint, ETrue);
	USB_EP_FIFO_START(endpoint) = endpoint * KFifoAreaUnits;
	USB_EP_FIFO_SIZE(endpoint) = usesLargeFifo ? KFifo512Bytes : KFifo64Bytes;
	USB_EP_MAX_PACKET_LOW(endpoint) = aInfo.iSize;
	USB_EP_MAX_PACKET_HIGH(endpoint) = 0;

	if (aRealEndpoint == KEp0_Out) {
		USB_EP_CONFIG(KEp0OutSlot) = 0;
		USB_EP_CONTROL(KEp0OutSlot) = USB_EP_CONTROL_ARM | KControlRequired;
		return KErrNone;
	}
	if (aRealEndpoint == KEp0_In) {
		USB_EP_CONTROL(KEp0InSlot) = USB_EP_CONTROL_IN_ENABLE | USB_EP_CONTROL_FLUSH;
		return KErrNone;
	}

	EnableEndpointEvents(endpoint, EFalse);
	USB_EP_CONFIG(RealEndpointToSlot(aRealEndpoint)) = 0;
	ArmData(endpoint);
	return KErrNone;
}

TInt DPmb8876Usb::DeConfigureEndpoint(TInt aRealEndpoint) {
	if (!iRunning)
		return KErrNotReady;
	TInt endpoint = aRealEndpoint >> 1;
	if (endpoint) {
		DropTransfer(endpoint);
		EnableEndpoint(endpoint, EFalse);
	}
	return KErrNone;
}

TInt DPmb8876Usb::SetupEndpointRead(TInt aRealEndpoint, TUsbcRequestCallback& aRequest) {
	if (!iRunning)
		return KErrNotReady;
	TInt endpoint = aRealEndpoint >> 1;
	if (iTransfers[endpoint].iRequest)
		return KErrInUse;
	StartTransfer(endpoint, aRequest);
	// A packet that came before the request does not interrupt again.
	if ((GetReadyEndpoints() | GetDoneEndpoints()) & BIT(endpoint))
		iService.Enque();
	return KErrNone;
}

TInt DPmb8876Usb::SetupEndpointWrite(TInt aRealEndpoint, TUsbcRequestCallback& aRequest) {
	if (!iRunning)
		return KErrNotReady;
	TInt endpoint = aRealEndpoint >> 1;
	TDataTransfer& transfer = iTransfers[endpoint];
	if (transfer.iRequest)
		return KErrInUse;
	TInt packetSize = USB_EP_MAX_PACKET_LOW(endpoint);
	transfer.iLoaded = 0;
	transfer.iEndsWithShortPacket = aRequest.iZlpReqd || !aRequest.iLength || aRequest.iLength % packetSize;
	ClearEndpointEvents(BIT(endpoint), BIT(endpoint));
	StartTransfer(endpoint, aRequest);
	USB_EP_CONFIG(RealEndpointToSlot(aRealEndpoint)) &= ~(USB_EP_CONFIG_ZLP | USB_EP_CONFIG_NAK);
	LoadData(endpoint);
	return KErrNone;
}

TInt DPmb8876Usb::CancelEndpointRead(TInt aRealEndpoint) {
	if (!iRunning)
		return KErrNotReady;
	DropTransfer(aRealEndpoint >> 1);
	return KErrNone;
}

TInt DPmb8876Usb::CancelEndpointWrite(TInt aRealEndpoint) {
	if (!iRunning)
		return KErrNotReady;
	if (aRealEndpoint == KEp0_In) {
		iEp0Write.iActive = EFalse;
		USB_EP_CONTROL(KEp0InSlot) = USB_EP_CONTROL_IN_ENABLE | USB_EP_CONTROL_FLUSH;
		return KErrNone;
	}
	TInt endpoint = aRealEndpoint >> 1;
	DropTransfer(endpoint);
	ArmData(endpoint);
	return KErrNone;
}

void DPmb8876Usb::StartTransfer(TInt aEndpoint, TUsbcRequestCallback& aRequest) {
	iTransfers[aEndpoint].iRequest = &aRequest;
	EnableEndpointEvents(aEndpoint, ETrue);
}

void DPmb8876Usb::DropTransfer(TInt aEndpoint) {
	EnableEndpointEvents(aEndpoint, EFalse);
	iTransfers[aEndpoint].iRequest = NULL;
}

void DPmb8876Usb::CompleteTransfer(TInt aEndpoint, TInt aError) {
	TUsbcRequestCallback* request = iTransfers[aEndpoint].iRequest;
	DropTransfer(aEndpoint);
	request->iError = aError;
	EndpointRequestComplete(request);
}

void DPmb8876Usb::LoadData(TInt aEndpoint) {
	TDataTransfer& transfer = iTransfers[aEndpoint];
	const TUsbcRequestCallback& request = *transfer.iRequest;
	TInt slot = aEndpoint + 1;
	TInt size = Min(request.iLength - transfer.iLoaded, GetByteCount(slot));
	WriteFifo(slot, request.iBufferStart + transfer.iLoaded, size);
	transfer.iLoaded += size;
	// The core ends the data with a short packet by itself, which is empty after a full one.
	if (transfer.iLoaded == request.iLength && transfer.iEndsWithShortPacket)
		USB_EP_CONTROL(slot) |= USB_EP_CONTROL_COMMIT;
}

void DPmb8876Usb::DataSent(TInt aEndpoint, TBool aDone) {
	TDataTransfer& transfer = iTransfers[aEndpoint];
	if (transfer.iLoaded < transfer.iRequest->iLength) {
		LoadData(aEndpoint);
		return;
	}
	TBool isFifoEmpty = (USB_EP_COUNT_HIGH(aEndpoint + 1) & USB_EP_COUNT_HIGH_EMPTY) != 0;
	if (transfer.iEndsWithShortPacket ? !aDone : !isFifoEmpty)
		return;
	transfer.iRequest->iTxBytes = transfer.iLoaded;
	CompleteTransfer(aEndpoint, KErrNone);
}

void DPmb8876Usb::DataReceived(TInt aEndpoint) {
	TUsbcRequestCallback& request = *iTransfers[aEndpoint].iRequest;
	TInt slot = aEndpoint + 1;
	TInt received = GetByteCount(slot);
	TInt size = Min(received, request.iLength);
	ReadFifo(slot, request.iBufferStart, size);
	if (size < received)
		USB_EP_CONTROL(slot) |= USB_EP_CONTROL_FLUSH;
	// A full packet leaves the FIFO armed, a short one does not.
	if (!(USB_EP_COUNT_HIGH(slot) & USB_EP_COUNT_HIGH_ARMED)) {
		USB_EP_CONFIG(slot) &= ~(USB_EP_CONFIG_ZLP | USB_EP_CONFIG_NAK);
		USB_EP_CONTROL(slot) |= USB_EP_CONTROL_ARM;
	}

	request.iRxPackets = 1;
	request.iPacketIndex[0] = 0;
	request.iPacketSize[0] = size;
	CompleteTransfer(aEndpoint, size < received ? KErrOverflow : KErrNone);
}

TInt DPmb8876Usb::StallEndpoint(TInt aRealEndpoint) {
	if (!iRunning)
		return KErrNotReady;
	if (aRealEndpoint > KEp0_In) {
		USB_EP_CONFIG(RealEndpointToSlot(aRealEndpoint)) |= USB_EP_CONFIG_STALL;
	} else if (!IsSetupPending()) {
		USB_EP_CONFIG(KEp0OutSlot) |= USB_EP_CONFIG_STALL;
		USB_EP_CONFIG(KEp0InSlot) |= USB_EP_CONFIG_STALL;
	}
	return KErrNone;
}

TInt DPmb8876Usb::ClearStallEndpoint(TInt aRealEndpoint) {
	if (!iRunning)
		return KErrNotReady;
	USB_EP_CONFIG(RealEndpointToSlot(aRealEndpoint)) &= ~USB_EP_CONFIG_STALL;
	return KErrNone;
}

TInt DPmb8876Usb::EndpointStallStatus(TInt aRealEndpoint) const {
	return iRunning && (USB_EP_CONFIG(RealEndpointToSlot(aRealEndpoint)) & USB_EP_CONFIG_STALL);
}

TInt DPmb8876Usb::EndpointErrorStatus(TInt _realEndpoint) const {
	return KErrNone;
}

// The core accepts any toggle in OUT packets.
TInt DPmb8876Usb::ResetDataToggle(TInt aRealEndpoint) {
	if (!iRunning)
		return KErrNotReady;
	if (aRealEndpoint > KEp0_In && IsIn(aRealEndpoint >> 1))
		USB_EP_CONFIG(RealEndpointToSlot(aRealEndpoint)) &= ~USB_EP_CONFIG_TOGGLE;
	return KErrNone;
}

TInt DPmb8876Usb::SetDeviceAddress(TInt aAddress) {
	iAddress = aAddress;
	iAddressPending = ETrue;
	return KErrNone;
}

void DPmb8876Usb::ReceiveSetup() {
	USB_EVENT_INT_STATUS = USB_EVENT_INT_STATUS_SETUP;
	for (TInt i = 0; i < KSetupSize; ++i)
		iEp0_RxBuf[i] = USB_SETUP_PACKET(i);
	// A newer packet may have replaced the bytes half way. It has raised the interrupt again.
	if (IsSetupPending())
		return;
	USB_GLOBAL_INT_STATUS = USB_GLOBAL_INT_STATUS_EP0_IN;

	iAddressPending = EFalse;
	FinishEp0Write(KErrPrematureEnd);
	RestartEp0();
	iEp0StatusIn = EnquireEp0NextState(iEp0_RxBuf) != EEp0StateDataIn;
	PassEp0Packet(KSetupSize);
}

void DPmb8876Usb::ReceiveEp0Data() {
	TInt size = GetByteCount(KEp0OutSlot);
	TBool isStatus = !size && (USB_EP_CONFIG(KEp0OutSlot) & USB_EP_CONFIG_ZLP);
	if (!size && !isStatus)
		return;
	ReadFifo(KEp0OutSlot, iEp0_RxBuf, size);
	ArmEp0Out();
	if (isStatus) {
		FinishEp0Write(KErrPrematureEnd);
	} else {
		PassEp0Packet(size);
	}
}

// The USB core keeps an unread packet in iEp0_RxBuf, so the next one has to wait in the hardware.
void DPmb8876Usb::PassEp0Packet(TInt aSize) {
	if (Ep0RequestComplete(KEp0_Out, aSize, KErrNone) != KErrNotFound)
		return;
	USB_GLOBAL_INT_ENABLE &= ~USB_GLOBAL_INT_ENABLE_EP0_OUT;
	USB_EVENT_INT_ENABLE &= ~USB_EVENT_INT_ENABLE_SETUP;
}

void DPmb8876Usb::ReleaseEp0() {
	USB_EVENT_INT_ENABLE |= USB_EVENT_INT_ENABLE_SETUP;
	USB_GLOBAL_INT_ENABLE |= USB_GLOBAL_INT_ENABLE_EP0_OUT;
	iService.Enque();
}

void DPmb8876Usb::Ep0ReadSetupPktProceed() {
	ReleaseEp0();
}

void DPmb8876Usb::Ep0ReceiveProceed() {
	ReleaseEp0();
}

// Endpoint zero is armed again as soon as its packet is read.
TInt DPmb8876Usb::SetupEndpointZeroRead() {
	return KErrNone;
}

TInt DPmb8876Usb::SetupEndpointZeroWrite(const TUint8* aData, TInt aLength, TBool aZlpRequired) {
	if (!iRunning)
		return KErrNotReady;
	if (iEp0Write.iActive)
		return KErrInUse;
	if (iEp0StatusIn && aLength)
		return KErrArgument;
	iEp0Write.iActive = ETrue;
	iEp0Write.iData = aData;
	iEp0Write.iLength = aLength;
	iEp0Write.iLoaded = 0;
	iEp0Write.iZlpLeft = aZlpRequired && aLength && !(aLength % KEp0PacketSize);
	if (iEp0StatusIn)
		return SendEp0ZeroByteStatusPacket();
	SendEp0Packet();
	return KErrNone;
}

TInt DPmb8876Usb::SendEp0ZeroByteStatusPacket() {
	if (!iRunning)
		return KErrNotReady;
	if (!IsSetupPending()) {
		USB_EP_CONFIG(KEp0InSlot) |= USB_EP_CONFIG_ZLP;
		USB_EP_CONFIG(KEp0InSlot) &= ~USB_EP_CONFIG_NAK;
	}
	return KErrNone;
}

void DPmb8876Usb::SendEp0Packet() {
	TInt size = Min(iEp0Write.iLength - iEp0Write.iLoaded, KEp0PacketSize);
	WriteFifo(KEp0InSlot, iEp0Write.iData + iEp0Write.iLoaded, size);
	iEp0Write.iLoaded += size;
	if (!size)
		iEp0Write.iZlpLeft = EFalse;
	// The answer to an aborted request must not reach the next one.
	if (!IsSetupPending())
		USB_EP_CONTROL(KEp0InSlot) |= USB_EP_CONTROL_COMMIT | USB_EP_CONTROL_ARM;
}

void DPmb8876Usb::Ep0PacketSent() {
	if (iAddressPending) {
		iAddressPending = EFalse;
		USB_DEVICE_ADDRESS = USB_DEVICE_ADDRESS_ENABLE | iAddress;
		if (iAddress)
			MoveToAddressState();
	}
	if (!iEp0Write.iActive)
		return;
	if (iEp0Write.iLoaded < iEp0Write.iLength || iEp0Write.iZlpLeft) {
		SendEp0Packet();
	} else {
		FinishEp0Write(KErrNone);
	}
}

void DPmb8876Usb::FinishEp0Write(TInt aError) {
	if (!iEp0Write.iActive)
		return;
	iEp0Write.iActive = EFalse;
	Ep0RequestComplete(KEp0_In, iEp0Write.iLoaded, aError);
}

DECLARE_STANDARD_EXTENSION() {
	TDynamicDfcQue* queue;
	TInt r = Kern::DynamicDfcQCreate(queue, KQueuePriority, KQueueName);
	if (r != KErrNone)
		return r;
	DPmb8876Usb* controller = new DPmb8876Usb(queue);
	r = controller ? controller->Create() : KErrNoMemory;
	if (r != KErrNone) {
		delete controller;
		queue->Destroy();
	}
	return r;
}
