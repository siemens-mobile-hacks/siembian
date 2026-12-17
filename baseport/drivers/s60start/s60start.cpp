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
	if (result != KErrNotFound) {
		if (result != KErrNone)
			RDebug::Printf("SIM history: startup error %d", result);
		return TFSStartup::StartSystem();
	}

	TVolumeInfo volume;
	if (iFs.Volume(volume, EDriveE) != KErrNone)
		return TFSStartup::StartSystem();

	if (volume.iName != _L("SIMBA-BT"))
		return TFSStartup::StartSystem();

	_LIT(KTest, "Z:\\sys\\bin\\bttest.exe");
	TEntry entry;
	if (iFs.Entry(KTest, entry) != KErrNone)
		return TFSStartup::StartSystem();

	RProcess test;
	TInt r = test.Create(KTest, KNullDesC);
	if (r != KErrNone) {
		RDebug::Printf("Cannot start bttest: %d", r);
		return r;
	}
	test.Resume();
	test.Close();
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	TS60Startup startup;
	startup.Init();
	startup.Run();
	TInt r = startup.StartSystem();
	startup.Close();
	return r;
}
