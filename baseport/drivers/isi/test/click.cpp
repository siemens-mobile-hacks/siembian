#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>

static TInt CheckClick() {
	TAny* on = reinterpret_cast<TAny*>(1);
	TBool state = EFalse;
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickLoud, NULL, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClickLoud, &state, NULL) != KErrNone || state ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickLoud, on, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClickLoud, &state, NULL) != KErrNone || !state ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickEnabled, on, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClickEnabled, &state, NULL) != KErrNone || !state) {
		return 40;
	}
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone) {
		return 41;
	}
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickOverridden, on, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClickOverridden, &state, NULL) != KErrNone || !state ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone) {
		return 42;
	}
	if (UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickOverridden, NULL, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalSetKeyClickEnabled, NULL, NULL) != KErrNone ||
		UserSvr::HalFunction(EHalGroupSound, ESoundHalKeyClick, NULL, NULL) != KErrNone) {
		return 43;
	}
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	TInt r = CheckClick();
	User::After(20000);
	RDebug::Print(_L("Key click regression result %d"), r);
	return r;
}
