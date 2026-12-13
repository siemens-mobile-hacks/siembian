#include <e32debug.h>
#include <f32file.h>

_LIT(KProbe, "E:\\probe.txt");
_LIT8(KFirst, "first");
_LIT8(KSecond, "second");

static TInt ReadProbe(RFs& aFs, TDes8& aData) {
	RFile file;
	TInt r = file.Open(aFs, KProbe, EFileRead);
	if (r != KErrNone)
		return r;
	r = file.Read(aData);
	file.Close();
	return r;
}

static void CheckCardL(RFs& aFs, const TDesC8& aExpected) {
	TBuf8<16> data;
	TInt r = ReadProbe(aFs, data);
	if (aExpected.Length() == 0 && r == KErrNotReady)
		return;
	User::LeaveIfError(r);
	if (data != aExpected || !data.Length())
		User::Leave(KErrCorrupt);
}

static void TestL() {
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	for (TInt i = 0; i < 4; ++i)
		CheckCardL(fs, KNullDesC8);

	for (TInt attempt = 0; attempt < 2; ++attempt) {
		RDebug::Printf("SD insert");
		User::After(1000000);
		CheckCardL(fs, KFirst);
		if (attempt)
			User::After(8000000);
		RDebug::Printf("SD remove");
		User::After(1000000);
		CheckCardL(fs, KNullDesC8);
	}

	RDebug::Printf("SD insert");
	User::After(1000000);
	CheckCardL(fs, KFirst);
	User::LeaveIfError(fs.FinaliseDrive(EDriveE, RFs::EFinal_RW));
	User::After(8000000);
	RDebug::Printf("SD swap");
	User::After(1000000);
	TBuf8<16> data;
	TInt r = ReadProbe(fs, data);
	if (r != KErrNotReady && (r != KErrNone || data != KSecond))
		User::Leave(KErrCorrupt);
	CheckCardL(fs, KSecond);
	TEntry entry;
	if (fs.Entry(_L("E:\\first.txt"), entry) != KErrNotFound)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(fs.Entry(_L("E:\\second.txt"), entry));

	RFile file;
	User::LeaveIfError(file.Open(fs, KProbe, EFileWrite));
	CleanupClosePushL(file);
	User::After(8000000);
	User::LeaveIfError(file.Write(_L8("stored")));
	User::LeaveIfError(file.Flush());
	CleanupStack::PopAndDestroy(&file);
	User::LeaveIfError(fs.FinaliseDrive(EDriveE, RFs::EFinal_RW));

	User::LeaveIfError(file.Open(fs, KProbe, EFileWrite | EFileWriteDirectIO));
	CleanupClosePushL(file);
	User::After(8000000);
	RDebug::Printf("SD restore");
	User::After(1000000);
	r = file.Write(_L8("bad"));
	CleanupStack::PopAndDestroy(&file);
	if (r != KErrNotReady && r != KErrDisMounted)
		User::Leave(KErrCorrupt);
	CheckCardL(fs, KFirst);
	CleanupStack::PopAndDestroy(&fs);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	RDebug::Printf("SD result %d", r);
	return r;
}
