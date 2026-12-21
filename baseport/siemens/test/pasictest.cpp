#include <kernel/kern_priv.h>
#include <pasic.h>

DECLARE_STANDARD_EXTENSION() {
	TInt r = Pasic::SetAudioMux(2, 0x41);
	if (r == KErrNone)
		r = Pasic::SetVoltage(EPasicMicBias, 1);
	if (r == KErrNone)
		r = Pasic::SetAudioMux(2, 2);
	TInt off = Pasic::SetVoltage(EPasicMicBias, 0);
	TInt reset = Pasic::SetAudioMux(2, 0);
	if (r != KErrNone)
		return r;
	return off != KErrNone ? off : reset;
}
