#ifndef __SIEMENS_DSP_AUDIO_H__
#define __SIEMENS_DSP_AUDIO_H__

#include <pmb8876_dsp.h>

extern const TPmb8876DspProgram KDspPrograms[];
extern const TInt KDspProgramCount;

void DspDispatchAudio(TAny* aPtr);
TInt DspSpeakerRateHz();

#endif
