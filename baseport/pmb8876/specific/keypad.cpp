#include <kernel/kernel.h>
#include <kernel/kpower.h>
#include <assp.h>
#include <e32keys.h>
#include <drivers/gpio.h>
#include <drivers/slider.h>
#include <pmb8876.h>
#include <pmb8876_keypad.h>

const TUint32 KKeypadCon = (1 << KEYPAD_CON_FIRST_REPEAT_DELAY_SHIFT) | (1 << KEYPAD_CON_NEXT_REPEAT_DELAY_SHIFT);
const TInt KKeypadPortCount = 3;
const TInt KKeypadPortColumns = 4;
const TInt KKeypadPortInputs = 8;
const TInt KMaxKeys = 32;
const TKeyboard KConfigKeyboardType = EKeyboard_Keypad;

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
	static void SliderIsr(TAny* aPtr);
	static void KeysDfcFn(TAny* aPtr);
	static void PowerUpDfcFn(TAny* aPtr);
	static void PowerDownDfcFn(TAny* aPtr);
	void ReportKeys(TUint32 aKeys);
	void KeyboardOn();
	void KeyboardOff();
	void ClearInterrupts();
	TUint32 DecodeKeys(const TUint32 aPorts[KKeypadPortCount]) const;
public:
	TMessageQue iMsgQ;
private:
	const TKeypadMatrix* iMatrix;
	TDfcQue* iDfcQ;
	TDfc iKeysDfc;
	TDfc iPowerUpDfc;
	TDfc iPowerDownDfc;
	TUint32 iPorts[KKeypadPortCount];
	TUint32 iKeys;
	TBool iKeyboardOn;
	TInt iSliderOpenPin;
	TUint32 iSliderState;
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
	iMatrix = &KeypadBoardSetUp(iSliderOpenPin);
	if ((iMatrix->iColumnCount + 1) * iMatrix->iInputCount > KMaxKeys)
		return KErrNotSupported;

	iDfcQ = Kern::DfcQue0();
	iKeysDfc.SetDfcQ(iDfcQ);
	iPowerUpDfc.SetDfcQ(iDfcQ);
	iPowerDownDfc.SetDfcQ(iDfcQ);
	iMsgQ.SetDfcQ(iDfcQ);

	TInt r = Interrupt::Bind(VIC_KEYPAD_INT0_IRQ, Isr, this);
	if (r != KErrNone)
		return r;
	r = Interrupt::Bind(VIC_KEYPAD_INT3_IRQ, Isr, this);
	if (r != KErrNone) {
		Interrupt::Unbind(VIC_KEYPAD_INT0_IRQ);
		return r;
	}

	if (iSliderOpenPin >= 0) {
		r = GPIO::BindInterrupt(iSliderOpenPin, SliderIsr, this);
		if (r != KErrNone) {
			Interrupt::Unbind(VIC_KEYPAD_INT3_IRQ);
			Interrupt::Unbind(VIC_KEYPAD_INT0_IRQ);
			return r;
		}
		r = GPIO::SetInterruptTrigger(iSliderOpenPin, GPIO::EEdgeBoth);
		GPIO::TGpioState state;
		if (r == KErrNone)
			r = GPIO::GetInputState(iSliderOpenPin, state);
		if (r == KErrNone)
			iSliderState = state == GPIO::ELow ? KSliderOpen : 0;
	}
	if (r == KErrNone)
		r = Kern::AddHalEntry(EHalGroupKeyboard, halFunction, this);
	if (r != KErrNone) {
		if (iSliderOpenPin >= 0)
			GPIO::UnbindInterrupt(iSliderOpenPin);
		Interrupt::Unbind(VIC_KEYPAD_INT3_IRQ);
		Interrupt::Unbind(VIC_KEYPAD_INT0_IRQ);
		return r;
	}

	iMsgQ.Receive();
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

void DKeyboardPmb8876::SliderIsr(TAny* aPtr) {
	static_cast<DKeyboardPmb8876*>(aPtr)->iKeysDfc.Add();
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
	keyboard.ReportKeys(keyboard.DecodeKeys(ports));
	if (keyboard.iSliderOpenPin < 0)
		return;
	GPIO::TGpioState state;
	if (GPIO::GetInputState(keyboard.iSliderOpenPin, state) != KErrNone)
		return;
	TBool open = state == GPIO::ELow;
	TBool wasOpen = keyboard.iSliderState & KSliderOpen;
	if (open == wasOpen)
		return;
	++keyboard.iSliderState;
	TInt code = open ? EStdKeySliderUp : EStdKeySliderDown;
	TRawEvent event;
	event.Set(TRawEvent::EKeyDown, code, 0);
	Kern::AddEvent(event);
	event.Set(TRawEvent::EKeyUp, code, 0);
	Kern::AddEvent(event);
}

TUint32 DKeyboardPmb8876::DecodeKeys(const TUint32 aPorts[KKeypadPortCount]) const {
	const TInt inputs = iMatrix->iInputCount;
	const TUint32 inputMask = (1u << inputs) - 1;
	const TInt groundRow = iMatrix->iColumnCount;
	TUint32 pressed[KKeypadPortCount * KKeypadPortColumns];
	TUint32 grounded = inputMask;
	for (TInt row = 0; row < iMatrix->iColumnCount; ++row) {
		TInt column = iMatrix->iColumns[row];
		pressed[row] = (~aPorts[column / KKeypadPortColumns] >> ((column % KKeypadPortColumns) * KKeypadPortInputs)) &
			inputMask;
		grounded &= pressed[row];
	}

	TUint32 keys = grounded << (groundRow * inputs);
	for (TInt row = 0; row < iMatrix->iColumnCount; ++row)
		keys |= (pressed[row] & ~grounded) << (row * inputs);
	return keys;
}

void DKeyboardPmb8876::ReportKeys(TUint32 aKeys) {
	TUint32 changed = aKeys ^ iKeys;
	for (TInt key = 0; changed; ++key, changed >>= 1) {
		TUint8 scanCode = iMatrix->iKeyMap[key];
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
	if (iSliderOpenPin >= 0) {
		GPIO::ClearInterrupt(iSliderOpenPin);
		GPIO::EnableInterrupt(iSliderOpenPin);
	}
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
	if (iSliderOpenPin >= 0)
		GPIO::DisableInterrupt(iSliderOpenPin);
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
			info().iDeviceKeys = iMatrix->iDeviceKeys;
			info().iAppsKeys = iMatrix->iAppsKeys;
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
		case KKeyboardHalSliderState:
			if (iSliderOpenPin < 0)
				return KErrNotSupported;
			kumemput32(a1, &iSliderState, sizeof(iSliderState));
			return KErrNone;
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
	TInt r = keyboard->Create();
	if (r != KErrNone)
		delete keyboard;
	return r;
}
