#ifndef SIEMENS_DSP_TEST_STEREO_CAPTURE_H
#define SIEMENS_DSP_TEST_STEREO_CAPTURE_H

#include <pasic.h>
#include <D1094XX.h>

static TInt EnableStereoCapture() {
	TInt r = Pasic::SetAudioMux(5, 3);
	if (r != KErrNone)
		return r;
	r = Pasic::SetRegister(D1094XX_STEREO_CONTROL, 1);
	if (r != KErrNone)
		return r;
	TUint8 gain = Pasic::Register(D1094XX_AMPLIFIER_GAIN_4_5) & D1094XX_AMPLIFIER_GAIN_4_5_GAIN;
	return Pasic::SetRegister(D1094XX_AMPLIFIER_GAIN_7_8, gain | D1094XX_AMPLIFIER_GAIN_7_8_PATH_7_SELECT);
}

#endif
