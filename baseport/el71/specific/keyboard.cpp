#include <kernel/kernel.h>
#include <kernel/kpower.h>
#include <assp.h>
#include <e32keys.h>
#include <pmb8876.h>

const TUint32 KKeypadInputConfig = GPIO_IS_ALT0 | GPIO_PS_ALT | GPIO_DIR_IN | GPIO_PDPU_PULLUP | GPIO_ENAQ_ON;
const TUint32 KKeypadOutputConfig = GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_PPEN_OPENDRAIN;
const TUint32 KKeypadIn5Out6Config = GPIO_OS_ALT1 | GPIO_PS_ALT | GPIO_PPEN_OPENDRAIN;
const TUint32 KKeypadCon = (1 << KEYPAD_CON_FIRST_REPEAT_DELAY_SHIFT) | (1 << KEYPAD_CON_NEXT_REPEAT_DELAY_SHIFT);
const TInt KKeypadPortCount = 3;

const TInt KKeypadInputs = 5;
// The scanned columns: KP_OUT0 to KP_OUT3 and KP_IN5 as column 6. A key to ground shows in all of them.
static const TInt KKeypadColumns[] = {0, 1, 2, 3, 6};
const TInt KKeypadColumnCount = sizeof(KKeypadColumns) / sizeof(KKeypadColumns[0]);
const TInt KGroundRow = KKeypadColumnCount;

static const TUint8 KKeyMap[KKeypadColumnCount + 1][KKeypadInputs] = {
	{EStdKeyNull, '1', '4', '7', EStdKeyNkpAsterisk},
	{EStdKeyNull, '2', '5', '8', '0'},
	{EStdKeyNull, '3', '6', '9', EStdKeyHash},
	{EStdKeyUpArrow, EStdKeyRightArrow, EStdKeyDevice3, EStdKeyLeftArrow, EStdKeyDownArrow},	// navigation key
	// send, music, play/pause, left and right soft keys
	{EStdKeyYes, EStdKeyApplication0, EStdKeyApplication1, EStdKeyDevice0, EStdKeyDevice1},
	// to ground: end call (ON_OFF_OUT of the PMIC drives KP_IN0), camera, push to talk, volume up and down
	{EStdKeyNo, EStdKeyApplication2, EStdKeyApplication3, EStdKeyIncVolume, EStdKeyDecVolume}
};

const TKeyboard KConfigKeyboardType = EKeyboard_Keypad;
const TInt KConfigKeyboardDeviceKeys = 3;
const TInt KConfigKeyboardAppsKeys = 4;

_LIT(KLitKeyboard, "Keyboard");

NONSHARABLE_CLASS(DKeyboardPmb8876) : public DPowerHandler {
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
	static void KeysDfcFn(TAny* aPtr);
	static void PowerUpDfcFn(TAny* aPtr);
	static void PowerDownDfcFn(TAny* aPtr);
	void ReportKeys(TUint32 aKeys);
	void KeyboardOn();
	void KeyboardOff();
	void ClearInterrupts();
	static TUint32 DecodeKeys(const TUint32 aPorts[KKeypadPortCount]);
public:
	TMessageQue iMsgQ;
private:
	TDfcQue* iDfcQ;
	TDfc iKeysDfc;
	TDfc iPowerUpDfc;
	TDfc iPowerDownDfc;
	TUint32 iPorts[KKeypadPortCount];
	TUint32 iKeys;
	TBool iKeyboardOn;
};

static TInt halFunction(TAny* aPtr, TInt aFunction, TAny* a1, TAny* a2) {
	return static_cast<DKeyboardPmb8876*>(aPtr)->HalFunction(aFunction, a1, a2);
}

static void rxMsg(TAny* aPtr) {
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	TMessageBase* msg = keyboard.iMsgQ.iMessage;
	if (msg)
		keyboard.HandleMsg(msg);
}

DKeyboardPmb8876::DKeyboardPmb8876()
	: DPowerHandler(KLitKeyboard),
	iMsgQ(rxMsg, this, NULL, 1),
	iKeysDfc(KeysDfcFn, this, 1),
	iPowerUpDfc(PowerUpDfcFn, this, 6),
	iPowerDownDfc(PowerDownDfcFn, this, 7) {
}

TInt DKeyboardPmb8876::Create() {
	iDfcQ = Kern::DfcQue0();
	iKeysDfc.SetDfcQ(iDfcQ);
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

	for (TInt pin = GPIO_KP_IN0; pin <= GPIO_KP_IN4; ++pin)
		GPIO_PIN(pin) = KKeypadInputConfig;
	for (TInt pin = GPIO_KP_OUT0; pin <= GPIO_KP_OUT3; ++pin)
		GPIO_PIN(pin) = KKeypadOutputConfig;
	GPIO_PIN(GPIO_KP_IN5) = KKeypadIn5Out6Config;
	KEYPAD_CON = KKeypadCon;
	KEYPAD_INT1_SRC = 0;
	KEYPAD_INT2_SRC = 0;

	Add();
	KeyboardOn();
	return KErrNone;
}

void DKeyboardPmb8876::ClearInterrupts() {
	KEYPAD_INT0_SRC = MOD_SRC_CLRR | MOD_SRC_SRE;
	KEYPAD_INT3_SRC = MOD_SRC_CLRR | MOD_SRC_SRE;
}

// INT0 comes with every change of the matrix while a key is pressed, INT3 when the last key is released; the
// ports hold the matrix the module debounced for that event
void DKeyboardPmb8876::Isr(TAny* aPtr) {
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	keyboard.ClearInterrupts();
	for (TInt i = 0; i < KKeypadPortCount; ++i)
		keyboard.iPorts[i] = KEYPAD_PORT(i);
	Interrupt::AddTimingEntropy();
	keyboard.iKeysDfc.Add();
}

void DKeyboardPmb8876::KeysDfcFn(TAny* aPtr) {
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	if (!keyboard.iKeyboardOn)
		return;
	TUint32 ports[KKeypadPortCount];
	TInt irq = NKern::DisableAllInterrupts();
	for (TInt i = 0; i < KKeypadPortCount; ++i)
		ports[i] = keyboard.iPorts[i];
	NKern::RestoreInterrupts(irq);
	keyboard.ReportKeys(DecodeKeys(ports));
}

TUint32 DKeyboardPmb8876::DecodeKeys(const TUint32 aPorts[KKeypadPortCount]) {
	const TUint32 KInputMask = (1u << KKeypadInputs) - 1;
	TUint32 pressed[KKeypadColumnCount];
	TUint32 grounded = KInputMask;
	for (TInt row = 0; row < KKeypadColumnCount; ++row) {
		TInt column = KKeypadColumns[row];
		pressed[row] = (~aPorts[column / 4] >> ((column % 4) * 8)) & KInputMask;
		grounded &= pressed[row];
	}

	TUint32 keys = grounded << (KGroundRow * KKeypadInputs);
	for (TInt row = 0; row < KKeypadColumnCount; ++row)
		keys |= (pressed[row] & ~grounded) << (row * KKeypadInputs);
	return keys;
}

void DKeyboardPmb8876::ReportKeys(TUint32 aKeys) {
	TUint32 changed = aKeys ^ iKeys;
	for (TInt key = 0; changed; ++key, changed >>= 1) {
		TUint8 scanCode = KKeyMap[key / KKeypadInputs][key % KKeypadInputs];
		if (!(changed & 1) || scanCode == EStdKeyNull)
			continue;
		TRawEvent event;
		event.Set(aKeys & (1u << key) ? TRawEvent::EKeyDown : TRawEvent::EKeyUp, scanCode, 0);
		Kern::AddEvent(event);
	}
	iKeys = aKeys;
}

void DKeyboardPmb8876::KeyboardOn() {
	if (iKeyboardOn)
		return;
	iKeyboardOn = ETrue;
	for (TInt i = 0; i < KKeypadPortCount; ++i)
		iPorts[i] = KEYPAD_PORT(i);
	ClearInterrupts();
	Interrupt::Enable(VIC_KEYPAD_INT0_IRQ);
	Interrupt::Enable(VIC_KEYPAD_INT3_IRQ);
	iKeysDfc.Enque();
}

void DKeyboardPmb8876::KeyboardOff() {
	if (!iKeyboardOn)
		return;
	iKeyboardOn = EFalse;
	Interrupt::Disable(VIC_KEYPAD_INT0_IRQ);
	Interrupt::Disable(VIC_KEYPAD_INT3_IRQ);
	iKeysDfc.Cancel();
	ReportKeys(0);
}

void DKeyboardPmb8876::PowerUpDfcFn(TAny* aPtr) {
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	keyboard.KeyboardOn();
	keyboard.PowerUpDone();
}

void DKeyboardPmb8876::PowerDownDfcFn(TAny* aPtr) {
	DKeyboardPmb8876& keyboard = *static_cast<DKeyboardPmb8876*>(aPtr);
	keyboard.KeyboardOff();
	keyboard.PowerDownDone();
}

void DKeyboardPmb8876::PowerUp() {
	iPowerUpDfc.Enque();
}

void DKeyboardPmb8876::PowerDown(TPowerState) {
	iPowerDownDfc.Enque();
}

void DKeyboardPmb8876::HandleMsg(TMessageBase* aMsg) {
	if (aMsg->iValue)
		KeyboardOn();
	else
		KeyboardOff();
	aMsg->Complete(KErrNone, ETrue);
}

TInt DKeyboardPmb8876::HalFunction(TInt aFunction, TAny* a1, TAny* /*a2*/) {
	switch (aFunction) {
		case EKeyboardHalKeyboardInfo: {
			TPckgBuf<TKeyboardInfoV01> info;
			info().iKeyboardType = KConfigKeyboardType;
			info().iDeviceKeys = KConfigKeyboardDeviceKeys;
			info().iAppsKeys = KConfigKeyboardAppsKeys;
			Kern::InfoCopy(*static_cast<TDes8*>(a1), info);
			return KErrNone;
		}
		case EKeyboardHalSetKeyboardState: {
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

DECLARE_STANDARD_EXTENSION() {
	DKeyboardPmb8876* keyboard = new DKeyboardPmb8876;
	if (keyboard == NULL)
		return KErrNoMemory;
	return keyboard->Create();
}
