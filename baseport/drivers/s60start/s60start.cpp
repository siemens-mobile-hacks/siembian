#include <e32std.h>
#include <e32std_private.h>
#include <e32debug.h>
#include "estart.h"

class TS60Startup : public TFSStartup {
public:
	virtual TInt StartSystem();
};

TInt TS60Startup::StartSystem() {
	TVolumeInfo volume;
	if (iFs.Volume(volume, EDriveE) != KErrNone)
		return TFSStartup::StartSystem();

	if (volume.iName != _L("SIMBA-BT"))
		return TFSStartup::StartSystem();

	_LIT(KTest, "Z:\\sys\\bin\\bttest.exe");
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
