#ifndef SIEMENS_DSP_EQUALIZER_MODULE_H
#define SIEMENS_DSP_EQUALIZER_MODULE_H

#ifdef DSP_JTAB_MODULES
#include "dsp_module.h"
#endif

namespace Equalizer {
const TUint16 KJob = 0x4b;
#ifdef DSP_JTAB_MODULES
extern const TDspJTabModule KModule;
#endif
}

#endif
