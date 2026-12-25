#ifndef __TESTBOARD_H__
#define __TESTBOARD_H__

#include <drivers/slider.h>
#include <e32svr.h>
#include <u32hal.h>

class TestBoard {
public:
	// Of the EL71 and the E71, which run the same image, only the EL71 has a slider.
	static TBool IsEl71() {
		TUint32 slider;
		return UserSvr::HalFunction(EHalGroupKeyboard, KKeyboardHalSliderState, &slider, NULL) == KErrNone;
	}
};

#endif
