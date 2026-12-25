#include <f32file.h>
#include "tap.h"

const TInt KQueries = 5;
const TInt KMaxQueryUs = 20000;

static TInt SlowestQueryUs(RFs& aFs) {
	TInt slowestUs = 0;
	for (TInt i = 0; i < KQueries; ++i) {
		TTime start;
		start.UniversalTime();
		TDriveInfo drive;
		aFs.Drive(drive, EDriveE);
		TVolumeInfo volume;
		aFs.Volume(volume, EDriveE);
		TTime end;
		end.UniversalTime();
		slowestUs = Max(slowestUs, TInt(end.MicroSecondsFrom(start).Int64()));
	}
	return slowestUs;
}

// F32 serves every drive in one thread, so a slow answer about the slot stops the music that plays from another drive.
GLDEF_C TInt E32Main() {
	RFs fs;
	TInt r = fs.Connect();
	Tap::Equal(r, KErrNone, "connect to the file server");
	if (r != KErrNone)
		return Tap::Finish();
	TVolumeInfo volume;
	Tap::Equal(fs.Volume(volume, EDriveE), KErrNotReady, "the slot is empty");
	Tap::InRange(SlowestQueryUs(fs), 0, KMaxQueryUs, "a known empty slot answers at once");
	fs.Close();
	return Tap::Finish();
}
