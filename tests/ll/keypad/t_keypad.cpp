#include <e32cons.h>
#include <drivers/slider.h>
#include <e32keys.h>
#include <e32svr.h>
#include <hal.h>
#include <u32hal.h>
#include "hostlink.h"
#include "tap.h"
#include "testboard.h"

const TInt KKeyTimeoutUs = 1000000;
const TInt KSilenceUs = 300000;
const TInt KMaxCommand = 32;
const TInt KMaxRepeats = 100;

struct TKeypadKey {
	const char* iHostKey;
	TInt iCode;
	const char* iName;
};

static const TKeypadKey KKeys[] = {
	{ "1", '1', "1" },
	{ "2", '2', "2" },
	{ "3", '3', "3" },
	{ "4", '4', "4" },
	{ "5", '5', "5" },
	{ "6", '6', "6" },
	{ "7", '7', "7" },
	{ "8", '8', "8" },
	{ "9", '9', "9" },
	{ "0", '0', "0" },
	{ "kp_multiply", '*', "star" },
	{ "kp_divide", '#', "hash" },
	{ "up", EKeyUpArrow, "up" },
	{ "down", EKeyDownArrow, "down" },
	{ "left", EKeyLeftArrow, "left" },
	{ "right", EKeyRightArrow, "right" },
	{ "ret", EKeyEnter, "centre" },
	{ "f1", EKeyDevice0, "left soft key" },
	{ "f2", EKeyBackspace, "right soft key" },
	{ "f3", EKeyYes, "send" },
	{ "f4", EKeyNo, "end call" },
	{ "kp_add", EKeyIncVolume, "volume up" },
	{ "kp_subtract", EKeyDecVolume, "volume down" }
};
const TInt KKeyCount = sizeof(KKeys) / sizeof(KKeys[0]);

static void RunHost(const char* aCommand) {
	TInt r = HostLink::Run(aCommand);
	if (r != KErrNone)
		Tap::Equal(r, KErrNone, aCommand);
}

static void SendKey(const char* aCommand, const char* aKey) {
	TBuf8<KMaxCommand> command;
	command.Copy(TPtrC8(reinterpret_cast<const TUint8*>(aCommand)));
	command.Append(TPtrC8(reinterpret_cast<const TUint8*>(aKey)));
	RunHost(reinterpret_cast<const char*>(command.PtrZ()));
}

static TInt ReadKey(CConsoleBase& aConsole, RTimer& aTimer, TInt aTimeoutUs) {
	TRequestStatus pressed;
	TRequestStatus expired;
	aConsole.Read(pressed);
	aTimer.After(expired, aTimeoutUs);
	User::WaitForRequest(pressed, expired);
	if (pressed == KRequestPending) {
		aConsole.ReadCancel();
		User::WaitForRequest(pressed);
		return KErrTimedOut;
	}
	aTimer.Cancel();
	User::WaitForRequest(expired);
	return pressed == KErrNone ? TInt(aConsole.KeyCode()) : pressed.Int();
}

// The console repeats a held key, so the keys that are already in its queue come first.
static TInt ReadAfterRepeats(CConsoleBase& aConsole, RTimer& aTimer, TInt aHeldKey) {
	TInt key = aHeldKey;
	for (TInt i = 0; i < KMaxRepeats && key == aHeldKey; ++i)
		key = ReadKey(aConsole, aTimer, KSilenceUs);
	return key;
}

static void TestKeys(CConsoleBase& aConsole, RTimer& aTimer) {
	for (TInt i = 0; i < KKeyCount; ++i) {
		SendKey("KEY_PRESS ", KKeys[i].iHostKey);
		Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), KKeys[i].iCode, KKeys[i].iName);
	}
	Tap::Equal(ReadKey(aConsole, aTimer, KSilenceUs), KErrTimedOut, "one press gives one key");
}

static void TestTwoKeys(CConsoleBase& aConsole, RTimer& aTimer) {
	SendKey("KEY_DOWN ", "1");
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), '1', "hold a key");
	SendKey("KEY_UP ", "1");
	Tap::Equal(ReadAfterRepeats(aConsole, aTimer, '1'), KErrTimedOut, "a released key stops");

	SendKey("KEY_DOWN ", "4");
	SendKey("KEY_DOWN ", "9");
	SendKey("KEY_UP ", "9");
	TBool first = EFalse;
	TBool second = EFalse;
	TInt key = ReadKey(aConsole, aTimer, KKeyTimeoutUs);
	for (TInt i = 0; i < KMaxRepeats && key >= 0; ++i) {
		first |= key == '4';
		second |= key == '9';
		key = ReadKey(aConsole, aTimer, KSilenceUs);
	}
	Tap::Check(first && second, "two keys at once both arrive");
	Tap::Equal(key, KErrTimedOut, "the second key stops while the first one is down");
	SendKey("KEY_UP ", "4");
	Tap::Equal(ReadKey(aConsole, aTimer, KSilenceUs), KErrTimedOut, "the release of the first key gives no key");
}

static void TestKeyboardOff(CConsoleBase& aConsole, RTimer& aTimer) {
	Tap::Equal(HAL::Set(HAL::EKeyboardState, EFalse), KErrNone, "switch the keyboard off");
	SendKey("KEY_PRESS ", "5");
	Tap::Equal(ReadKey(aConsole, aTimer, KSilenceUs), KErrTimedOut, "a keyboard that is off is silent");
	Tap::Equal(HAL::Set(HAL::EKeyboardState, ETrue), KErrNone, "switch the keyboard on");
	SendKey("KEY_PRESS ", "5");
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), '5', "the keyboard works again");

	SendKey("KEY_DOWN ", "7");
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), '7', "hold a key again");
	HAL::Set(HAL::EKeyboardState, EFalse);
	Tap::Equal(ReadAfterRepeats(aConsole, aTimer, '7'), KErrTimedOut, "a held key stops with the keyboard");
	SendKey("KEY_UP ", "7");
	HAL::Set(HAL::EKeyboardState, ETrue);
	Tap::Equal(ReadKey(aConsole, aTimer, KSilenceUs), KErrTimedOut, "no key comes from the time without the keyboard");
}

static void TestSlider(CConsoleBase& aConsole, RTimer& aTimer) {
	TUint32 state = 0;
	UserSvr::HalFunction(EHalGroupKeyboard, KKeyboardHalSliderState, &state, NULL);
	Tap::Check(state & KSliderOpen, "the slider starts open");
	RunHost("SLIDER closed");
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), EKeySliderDown, "close the slider");
	RunHost("SLIDER open");
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), EKeySliderUp, "open the slider");
	TUint32 current = 0;
	UserSvr::HalFunction(EHalGroupKeyboard, KKeyboardHalSliderState, &current, NULL);
	Tap::Equal(current - state, 2, "the state counts both moves");

	HAL::Set(HAL::EKeyboardState, EFalse);
	RunHost("SLIDER closed");
	Tap::Equal(ReadKey(aConsole, aTimer, KSilenceUs), KErrTimedOut, "the slider is silent while the keyboard is off");
	HAL::Set(HAL::EKeyboardState, ETrue);
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), EKeySliderDown, "the keyboard reports the missed move");
	RunHost("SLIDER open");
	Tap::Equal(ReadKey(aConsole, aTimer, KKeyTimeoutUs), EKeySliderUp, "open the slider again");
}

GLDEF_C TInt E32Main() {
	if (!HostLink::IsEmulator()) {
		Tap::Skip("keypad", "only the emulator can press the keys");
		return Tap::Finish();
	}
	CTrapCleanup* cleanup = CTrapCleanup::New();
	CConsoleBase* console = NULL;
	TRAPD(r, console = Console::NewL(_L("keypad"), TSize(KConsFullScreen, KConsFullScreen)));
	RTimer timer;
	if (r == KErrNone)
		r = timer.CreateLocal();
	Tap::Equal(r, KErrNone, "open a console");
	if (r == KErrNone) {
		TestKeys(*console, timer);
		TestTwoKeys(*console, timer);
		TestKeyboardOff(*console, timer);
		if (TestBoard::IsEl71()) {
			SendKey("KEY_PRESS ", "f8");
			Tap::Equal(ReadKey(*console, timer, KKeyTimeoutUs), EKeyApplication2, "camera");
			TestSlider(*console, timer);
		} else {
			Tap::Skip("camera key and slider", "the E71 has neither");
		}
	}
	timer.Close();
	delete console;
	delete cleanup;
	return Tap::Finish();
}
