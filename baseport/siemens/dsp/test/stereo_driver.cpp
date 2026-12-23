#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>
#include "stereo_capture.h"
#include "../sound_hal.h"

static TInt SoundHal(TAny*, TInt aFunction, TAny*, TAny*) {
	switch (aFunction) {
		case KSoundHalSpeakerRateHz:
			return DspSpeakerRateHz();
		case 0x81:
			return EnableStereoCapture();
		case 0x82:
			return Pasic::Register(D1094XX_AMPLIFIER_GAIN_4_5) & D1094XX_AMPLIFIER_GAIN_4_5_GAIN;
		default:
			return KErrNotSupported;
	}
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = DspInit();
	if (r != KErrNone)
		return r;
	return Kern::AddHalEntry(EHalGroupSound, SoundHal, NULL);
}
