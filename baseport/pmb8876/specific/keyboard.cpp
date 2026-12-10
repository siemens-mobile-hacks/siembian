// PMB8876 (S-Gold2) keyboard extension for the EL71, after template_variant/specific/keyboard_interrupt.cpp: the
// KEYPAD module scans the key matrix and debounces it; the driver turns its column states into key events.
//
// The KEYPAD registers and interrupts follow the hardware-validated pmb887x-emu BSP test bsp/unit/keypad; the pin
// set-up and KEYPAD_CON are those the EL71 firmware writes (traced with --trace-io KEYPAD,GPIO). The key matrix
// is that of the EL71 board description, bsp/lib/data/board/siemens-el71.toml and include/siemens-sg2-elka.toml.

#include <kernel/kernel.h>
#include <kernel/kpower.h>
#include <assp.h>
#include <e32keys.h>
#include <pmb8876.h>

// GPIO
const TUint KHoGpioPin = 0x20;					// one word per pin
const TUint32 KGpioIsAlt0 = 0x00000001;
const TUint32 KGpioOsAlt0 = 0x00000010;
const TUint32 KGpioOsAlt1 = 0x00000020;
const TUint32 KGpioPpenOpenDrain = 0x00001000;
const TUint32 KGpioPdpuPullUp = 0x00002000;
const TUint32 KGpioEnaqOn = 0x00008000;

enum TKeypadPin
	{
	EGpioKpIn0 = 0,
	EGpioKpIn4 = 4,
	EGpioKpIn5Out6 = 5,
	EGpioKpOut0 = 7,
	EGpioKpOut3 = 10
	};

// KEYPAD
const TUint KHoKeypadCon = 0x10;
const TUint KHoKeypadPort = 0x18;				// KEYPAD_PORT0 to KEYPAD_PORT2: four columns of eight inputs each
const TUint KHoKeypadInt0Src = 0xF0;
const TUint KHoKeypadInt3Src = 0xFC;
const TUint32 KKeypadConEl71 = 0x00000101;
const TUint32 KModSrcSre = 0x00001000;
const TUint32 KModSrcClrr = 0x00004000;

const TInt KKeypadInputs = 5;					// KP_IN0 to KP_IN4
// The scanned columns: KP_OUT0 to KP_OUT3 and KP_IN5 as column 6. A key to ground shows in all of them.
static const TInt KKeypadColumns[] = {0, 1, 2, 3, 6};
const TInt KKeypadColumnCount = sizeof(KKeypadColumns) / sizeof(KKeypadColumns[0]);
const TInt KGroundRow = KKeypadColumnCount;

// The standard scan code of the key at each input of each scanned column and of ground (EStdKeyNull: no key)
static const TUint8 KKeyMap[KKeypadColumnCount + 1][KKeypadInputs] =
	{
	{EStdKeyNull, '1', '4', '7', EStdKeyNkpAsterisk},
	{EStdKeyNull, '2', '5', '8', '0'},
	{EStdKeyNull, '3', '6', '9', EStdKeyHash},
	{EStdKeyUpArrow, EStdKeyRightArrow, EStdKeyEnter, EStdKeyLeftArrow, EStdKeyDownArrow},	// navigation key
	// send, music, play/pause, left and right soft keys; the right soft key is the clear key of the shell
	{EStdKeyYes, EStdKeyApplication0, EStdKeyApplication1, EStdKeyDevice0, EStdKeyBackspace},
	// to ground: end call (ON_OFF_OUT of the PMIC drives KP_IN0), camera, push to talk, volume up and down
	{EStdKeyNo, EStdKeyApplication2, EStdKeyApplication3, EStdKeyIncVolume, EStdKeyDecVolume}
	};

// While a key is held, the column states are read again at this interval: the module raises INT0 when a key is
// pressed and INT3 when the keys are released, and nothing while a key is held (bsp/unit/keypad)
const TInt KKeypadPollMs = 20;

const TKeyboard KConfigKeyboardType = EKeyboard_Keypad;
const TInt KConfigKeyboardDeviceKeys = 0;
const TInt KConfigKeyboardAppsKeys = 0;

_LIT(KLitKeyboard, "Keyboard");

NONSHARABLE_CLASS(DKeyboardPmb8876) : public DPowerHandler
	{
public:
	DKeyboardPmb8876();
	TInt Create();
	TInt HalFunction(TInt aFunction, TAny* a1, TAny* a2);
	void HandleMsg(TMessageBase* aMsg);
public:
	virtual void PowerUp();
	virtual void PowerDown(TPowerState);
private:
	static void Isr(TAny* aPtr);
	static void ScanDfcFn(TAny* aPtr);
	static void PowerUpDfcFn(TAny* aPtr);
	static void PowerDownDfcFn(TAny* aPtr);
	void Scan();
	void ReportKeys(TUint32 aKeys);
	void KeyboardOn();
	void KeyboardOff();
	void ClearInterrupts();
	static TUint32 ReadKeys();
public:
	TMessageQue iMsgQ;
private:
	TDfcQue* iDfcQ;
	TDfc iScanDfc;
	TDfc iPowerUpDfc;
	TDfc iPowerDownDfc;
	NTimer iPollTimer;
	TUint32 iKeys;
	TBool iKeyboardOn;
	};

static TInt halFunction(TAny* aPtr, TInt aFunction, TAny* a1, TAny* a2)
	{
	return static_cast<DKeyboardPmb8876*>(aPtr)->HalFunction(aFunction, a1, a2);
	}

static void rxMsg(TAny* aPtr)
	{
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	TMessageBase* msg = keyboard.iMsgQ.iMessage;
	if (msg)
		keyboard.HandleMsg(msg);
	}

DKeyboardPmb8876::DKeyboardPmb8876()
	: DPowerHandler(KLitKeyboard),
	iMsgQ(rxMsg, this, NULL, 1),
	iScanDfc(ScanDfcFn, this, 1),
	iPowerUpDfc(PowerUpDfcFn, this, 6),
	iPowerDownDfc(PowerDownDfcFn, this, 7)
	{
	}

TInt DKeyboardPmb8876::Create()
	{
	iDfcQ = Kern::DfcQue0();
	iScanDfc.SetDfcQ(iDfcQ);
	iPowerUpDfc.SetDfcQ(iDfcQ);
	iPowerDownDfc.SetDfcQ(iDfcQ);
	iMsgQ.SetDfcQ(iDfcQ);
	iMsgQ.Receive();

	TInt r = Kern::AddHalEntry(EHalGroupKeyboard, halFunction, this);
	if (r != KErrNone)
		return r;
	r = Interrupt::Bind(VIC_KEYPAD_INT0_IRQ, Isr, this);
	if (r != KErrNone)
		return r;
	r = Interrupt::Bind(VIC_KEYPAD_INT3_IRQ, Isr, this);
	if (r != KErrNone)
		return r;

	for (TInt pin = EGpioKpIn0; pin <= EGpioKpIn4; ++pin)
		AsspRegister::Write32(KHwBaseGpio + KHoGpioPin + pin * 4, KGpioIsAlt0 | KGpioPdpuPullUp | KGpioEnaqOn);
	for (TInt pin = EGpioKpOut0; pin <= EGpioKpOut3; ++pin)
		AsspRegister::Write32(KHwBaseGpio + KHoGpioPin + pin * 4, KGpioOsAlt0 | KGpioPpenOpenDrain);
	AsspRegister::Write32(KHwBaseGpio + KHoGpioPin + EGpioKpIn5Out6 * 4, KGpioOsAlt1 | KGpioPpenOpenDrain);
	AsspRegister::Write32(KHwBaseKeypad + KHoKeypadCon, KKeypadConEl71);

	Add();
	KeyboardOn();
	return KErrNone;
	}

void DKeyboardPmb8876::ClearInterrupts()
	{
	AsspRegister::Write32(KHwBaseKeypad + KHoKeypadInt0Src, KModSrcClrr | KModSrcSre);
	AsspRegister::Write32(KHwBaseKeypad + KHoKeypadInt3Src, KModSrcClrr | KModSrcSre);
	}

void DKeyboardPmb8876::Isr(TAny* aPtr)
	{
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	keyboard.ClearInterrupts();
	Interrupt::AddTimingEntropy();
	keyboard.iScanDfc.Add();
	}

void DKeyboardPmb8876::ScanDfcFn(TAny* aPtr)
	{
	static_cast<DKeyboardPmb8876*>(aPtr)->Scan();
	}

// One bit per key, bit (row * KKeypadInputs + input) for the rows of KKeyMap
TUint32 DKeyboardPmb8876::ReadKeys()
	{
	const TUint32 KInputMask = (1u << KKeypadInputs) - 1;
	TUint32 pressed[KKeypadColumnCount];
	TUint32 grounded = KInputMask;
	for (TInt row = 0; row < KKeypadColumnCount; ++row)
		{
		TInt column = KKeypadColumns[row];
		TUint32 port = ~AsspRegister::Read32(KHwBaseKeypad + KHoKeypadPort + (column / 4) * 4);
		pressed[row] = (port >> ((column % 4) * 8)) & KInputMask;
		grounded &= pressed[row];
		}

	TUint32 keys = grounded << (KGroundRow * KKeypadInputs);
	for (TInt row = 0; row < KKeypadColumnCount; ++row)
		keys |= (pressed[row] & ~grounded) << (row * KKeypadInputs);
	return keys;
	}

void DKeyboardPmb8876::Scan()
	{
	if (!iKeyboardOn)
		return;

	ReportKeys(ReadKeys());
	if (iKeys)
		iPollTimer.OneShot(NKern::TimerTicks(KKeypadPollMs), iScanDfc);
	}

// Send a key event for every key whose state differs from the last one reported
void DKeyboardPmb8876::ReportKeys(TUint32 aKeys)
	{
	TUint32 changed = aKeys ^ iKeys;
	for (TInt key = 0; changed; ++key, changed >>= 1)
		{
		TUint8 scanCode = KKeyMap[key / KKeypadInputs][key % KKeypadInputs];
		if (!(changed & 1) || scanCode == EStdKeyNull)
			continue;
		TRawEvent event;
		event.Set(aKeys & (1u << key) ? TRawEvent::EKeyDown : TRawEvent::EKeyUp, scanCode, 0);
		Kern::AddEvent(event);
		}
	iKeys = aKeys;
	}

void DKeyboardPmb8876::KeyboardOn()
	{
	if (iKeyboardOn)
		return;
	iKeyboardOn = ETrue;
	ClearInterrupts();
	Interrupt::Enable(VIC_KEYPAD_INT0_IRQ);
	Interrupt::Enable(VIC_KEYPAD_INT3_IRQ);
	iScanDfc.Enque();
	}

void DKeyboardPmb8876::KeyboardOff()
	{
	if (!iKeyboardOn)
		return;
	iKeyboardOn = EFalse;
	Interrupt::Disable(VIC_KEYPAD_INT0_IRQ);
	Interrupt::Disable(VIC_KEYPAD_INT3_IRQ);
	iPollTimer.Cancel();
	iScanDfc.Cancel();
	ReportKeys(0);
	}

void DKeyboardPmb8876::PowerUpDfcFn(TAny* aPtr)
	{
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	keyboard.KeyboardOn();
	keyboard.PowerUpDone();
	}

void DKeyboardPmb8876::PowerDownDfcFn(TAny* aPtr)
	{
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	keyboard.KeyboardOff();
	keyboard.PowerDownDone();
	}

void DKeyboardPmb8876::PowerUp()
	{
	iPowerUpDfc.Enque();
	}

void DKeyboardPmb8876::PowerDown(TPowerState)
	{
	iPowerDownDfc.Enque();
	}

void DKeyboardPmb8876::HandleMsg(TMessageBase* aMsg)
	{
	if (aMsg->iValue)
		KeyboardOn();
	else
		KeyboardOff();
	aMsg->Complete(KErrNone, ETrue);
	}

TInt DKeyboardPmb8876::HalFunction(TInt aFunction, TAny* a1, TAny* /*a2*/)
	{
	switch (aFunction)
		{
		case EKeyboardHalKeyboardInfo:
			{
			TPckgBuf<TKeyboardInfoV01> info;
			info().iKeyboardType = KConfigKeyboardType;
			info().iDeviceKeys = KConfigKeyboardDeviceKeys;
			info().iAppsKeys = KConfigKeyboardAppsKeys;
			Kern::InfoCopy(*static_cast<TDes8*>(a1), info);
			return KErrNone;
			}
		case EKeyboardHalSetKeyboardState:
			{
			if (!Kern::CurrentThreadHasCapability(ECapabilityPowerMgmt,
					__PLATSEC_DIAGNOSTIC_STRING("Checked by Hal function EKeyboardHalSetKeyboardState")))
				return KErrPermissionDenied;
			TThreadMessage& m = Kern::Message();
			m.iValue = reinterpret_cast<TBool>(a1);
			m.SendReceive(&iMsgQ);
			return KErrNone;
			}
		case EKeyboardHalKeyboardState:
			kumemput32(a1, &iKeyboardOn, sizeof(iKeyboardOn));
			return KErrNone;
		default:
			return KErrNotSupported;
		}
	}

DECLARE_STANDARD_EXTENSION()
	{
	DKeyboardPmb8876* keyboard = new DKeyboardPmb8876;
	if (keyboard == NULL)
		return KErrNoMemory;
	return keyboard->Create();
	}
