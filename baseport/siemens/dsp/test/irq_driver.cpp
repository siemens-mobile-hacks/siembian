#include <kernel/kern_priv.h>
#include <assp.h>
#include <pmb8876.h>
#include <pmb8876_dsp.h>
#include "irq.h"

static TInt AudioFault(TAny*, TInt aFunction, TAny*, TAny*) {
	const TUint pair = KDspMidiFlag | (1 << 7);
	switch (aFunction) {
		case EReadTimeUs:
			return STM_TIM0;
		case EMaskAudio:
			return Interrupt::Disable(VIC_SCU_DSP1_IRQ);
		case EDropPcm:
		case EDropMidi:
		case EStallMidi: {
			TUint flag = aFunction == EDropPcm ? 1 << 8 : KDspMidiFlag;
			if ((DSP_COM_STATUS & flag) || !(SCU_DSP_SRC(1) & MOD_SRC_SRR))
				return KErrNotReady;
			SCU_DSP_SRC(1) = MOD_SRC_CLRR | MOD_SRC_SRE;
			if (aFunction == EStallMidi) {
				const TUint16 idle[] = { 0x500, 0x4b6d, 0, 0x3e9 };
				TInt r = DspCommand(2, 45, idle, 4);
				if (r != KErrNone)
					return r;
				DSP_COM_SET = KDspMidiFlag;
			}
			return KErrNone;
		}
		case EReleasedPair:
			if (!(SCU_DSP_SRC(1) & MOD_SRC_SRR) || (DSP_COM_STATUS & pair))
				return KErrNotReady;
			return KErrNone;
		case ERefilledPair:
			return (DSP_COM_STATUS & pair) == pair ? KErrNone : KErrNotReady;
		case ERestoreAudio:
			return Interrupt::Enable(VIC_SCU_DSP1_IRQ);
	}
	return KErrNotSupported;
}

DECLARE_STANDARD_EXTENSION() {
	TInt r = DspInit();
	if (r != KErrNone)
		return r;
	return Kern::AddHalEntry(EHalGroupSound, AudioFault, NULL);
}
