#include <kernel/kern_priv.h>
#include <siemens_board.h>
#include <e32keys.h>
#include <pmb8876.h>
#include <pmb8876_keypad.h>
#include <drivers/slider.h>
#include "siemens_slider.h"

const TUint32 KKeypadInputConfig = GPIO_IS_ALT0 | GPIO_PS_ALT | GPIO_DIR_IN | GPIO_PDPU_PULLUP | GPIO_ENAQ_ON;
const TUint32 KKeypadOutputConfig = GPIO_OS_ALT0 | GPIO_PS_ALT | GPIO_PPEN_OPENDRAIN;
const TUint32 KKeypadIn5Out6Config = GPIO_OS_ALT1 | GPIO_PS_ALT | GPIO_PPEN_OPENDRAIN;

const TInt KKeypadInputs = 5;
// The scanned columns: KP_OUT0 to KP_OUT3 and KP_IN5 as column 6
static const TInt KKeypadColumns[] = {0, 1, 2, 3, 6};
const TInt KKeypadColumnCount = sizeof(KKeypadColumns) / sizeof(KKeypadColumns[0]);

static const TUint8 KKeyMap[KKeypadColumnCount + 1][KKeypadInputs] = {
	{EStdKeyNull, '1', '4', '7', EStdKeyNkpAsterisk},
	{EStdKeyNull, '2', '5', '8', '0'},
	{EStdKeyNull, '3', '6', '9', EStdKeyHash},
	{EStdKeyUpArrow, EStdKeyRightArrow, EStdKeyDevice3, EStdKeyLeftArrow, EStdKeyDownArrow},	// navigation key
	// send, Menu, power menu, left and right soft keys
	{EStdKeyYes, EStdKeyApplication0, EStdKeyDevice2, EStdKeyDevice0, EStdKeyDevice1},
	// to ground: end call (ON_OFF_OUT of the PMIC drives KP_IN0), camera, Clear, volume up and down
	{EStdKeyNo, EStdKeyApplication2, EStdKeyBackspace, EStdKeyIncVolume, EStdKeyDecVolume}
};

static const TKeypadMatrix KSg2Keypad = {
	KKeypadInputs,
	KKeypadColumns,
	KKeypadColumnCount,
	&KKeyMap[0][0],
	3,
	4
};

static DSlider* TheSlider;

TInt KeypadBoardCreate(const TKeypadMatrix*& aMatrix) {
	for (TInt pin = GPIO_KP_IN0; pin <= GPIO_KP_IN4; ++pin)
		GPIO_PIN(pin) = KKeypadInputConfig;
	for (TInt pin = GPIO_KP_OUT0; pin <= GPIO_KP_OUT3; ++pin)
		GPIO_PIN(pin) = KKeypadOutputConfig;
	GPIO_PIN(GPIO_KP_IN5) = KKeypadIn5Out6Config;
	aMatrix = &KSg2Keypad;

	TInt sliderOpenPin = static_cast<SiemensBoard*>(Arch::TheAsic())->iModel->iSliderOpenPin;
	if (sliderOpenPin == KErrNotFound)
		return KErrNone;
	TheSlider = new DSlider(sliderOpenPin);
	if (TheSlider == NULL)
		return KErrNoMemory;
	return TheSlider->Create();
}

void KeypadBoardStateChanged(TBool aOn) {
	if (TheSlider == NULL)
		return;
	if (aOn)
		TheSlider->Enable();
	else
		TheSlider->Disable();
}

TInt KeypadBoardHalFunction(TInt aFunction, TAny* a1, TAny* /*a2*/) {
	if (aFunction != KKeyboardHalSliderState || TheSlider == NULL)
		return KErrNotSupported;
	TUint32 state = TheSlider->State();
	kumemput32(a1, &state, sizeof(state));
	return KErrNone;
}
