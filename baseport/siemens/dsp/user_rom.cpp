#include <kernel/kernel.h>
#include "dsp_audio.h"

static const TUint8 KDsp0800[] = {
#include <siemens-dsp-0800.inc>
};
static const TUint8 KDsp0801[] = {
#include <siemens-dsp-0801.inc>
};

const TPmb8876DspProgram KDspPrograms[] = {
	{ 0x0800, KDsp0800, sizeof(KDsp0800) },
	{ 0x0801, KDsp0801, sizeof(KDsp0801) }
};
const TInt KDspProgramCount = sizeof(KDspPrograms) / sizeof(KDspPrograms[0]);
