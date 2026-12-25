#include "hostlink.h"
#include "tap.h"
#include "testdrive.h"

_LIT(KRoot, "E:\\");
_LIT(KProbe, "E:\\probe.txt");
_LIT8(KFirst, "first text");
_LIT8(KStored, "stored");
// The slot powers the card down after five seconds without a request.
const TInt KSlotIdleUs = 7000000;

static void TestIdleWrite(RFs& aFs) {
	RFile file;
	TInt r = file.Open(aFs, KProbe, EFileWrite | EFileWriteDirectIO);
	Tap::Equal(r, KErrNone, "open the file for writing");
	if (r != KErrNone)
		return;
	User::After(KSlotIdleUs);
	r = file.Write(0, KStored);
	if (r == KErrNone)
		r = file.SetSize(KStored().Length());
	file.Close();
	Tap::Equal(r, KErrNone, "write after the slot was idle");
}

static TBool HasStoredText(RFs& aFs) {
	RFile file;
	if (file.Open(aFs, KProbe, EFileRead | EFileReadDirectIO) != KErrNone)
		return EFalse;
	TBuf8<16> data;
	TInt r = file.Read(data);
	file.Close();
	return r == KErrNone && data == KStored;
}

GLDEF_C TInt E32Main() {
	if (!HostLink::IsEmulator()) {
		Tap::Skip("SD card", "formats the card, so it only runs in the emulator");
		return Tap::Finish();
	}
	RFs fs;
	Tap::Equal(fs.Connect(), KErrNone, "connect to the file server");
	Tap::Equal(TestDrive::Mount(fs, _L("elocal"), _L("FAT"), EDriveE), KErrCorrupt, "a blank card has no file system");
	Tap::Equal(TestDrive::Format(fs, KRoot), KErrNone, "format the card");
	Tap::Equal(TestDrive::WriteFile(fs, KProbe, KFirst), KErrNone, "write a file");
	Tap::Check(TestDrive::Contains(fs, KProbe, KFirst), "read the file");
	TestIdleWrite(fs);
	User::After(KSlotIdleUs);
	Tap::Check(HasStoredText(fs), "read the card after the slot was idle");
	fs.Close();
	return Tap::Finish();
}
