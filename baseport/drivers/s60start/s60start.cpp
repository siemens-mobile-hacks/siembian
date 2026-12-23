#include <e32std.h>
#include <e32std_private.h>
#include <e32debug.h>
#include "estart.h"

class TS60Startup : public TFSStartup {
public:
	virtual TInt StartSystem();
};

TInt TS60Startup::StartSystem() {
	_LIT(KSlider, "Z:\\sys\\bin\\slider.exe");
	RProcess slider;
	TInt sliderResult = slider.Create(KSlider, KNullDesC);
	if (sliderResult == KErrNone) {
		slider.Resume();
		slider.Close();
	} else if (sliderResult != KErrNotFound) {
		RDebug::Printf("Slider: startup error %d", sliderResult);
	}

	_LIT(KStore, "Z:\\sys\\bin\\simstore.exe");
	RProcess store;
	TInt result = store.Create(KStore, KNullDesC);
	if (result == KErrNone) {
		TRequestStatus ready;
		store.Rendezvous(ready);
		if (ready == KRequestPending)
			store.Resume();
		else
			store.Kill(KErrGeneral);
		User::WaitForRequest(ready);
		result = ready.Int();
		store.Close();
	}
	if (result != KErrNone && result != KErrNotFound)
		RDebug::Printf("SIM history: startup error %d", result);
	return TFSStartup::StartSystem();
}

GLDEF_C TInt E32Main() {
	TS60Startup startup;
	startup.Init();
	startup.Run();
	TInt r = startup.StartSystem();
	startup.Close();
	return r;
}
