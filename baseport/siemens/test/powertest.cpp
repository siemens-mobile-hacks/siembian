#include <e32debug.h>
#include <e32power.h>
#include <e32hal.h>
#include <f32file.h>

_LIT8(KRestart, "Simba warm restart");
_LIT8(KOff, "Simba power off");

static TPowerState CheckStorageL(RFs& aFs, const TDesC& aPath) {
	RFile file;
	TInt r = file.Create(aFs, aPath, EFileWrite);
	if (r == KErrAlreadyExists) {
		User::LeaveIfError(file.Open(aFs, aPath, EFileWrite));
	} else {
		User::LeaveIfError(r);
	}
	CleanupClosePushL(file);

	TPowerState state = EPwRestart;
	if (r == KErrNone) {
		User::LeaveIfError(file.Write(KRestart));
	} else {
		TBuf8<32> data;
		User::LeaveIfError(file.Read(data));
		if (data == KOff) {
			CleanupStack::PopAndDestroy(&file);
			return EPwActive;
		}
		if (data != KRestart)
			User::Leave(KErrCorrupt);
		state = EPwOff;
		User::LeaveIfError(file.SetSize(0));
		User::LeaveIfError(file.Write(0, KOff));
	}
	User::LeaveIfError(file.Flush());
	CleanupStack::PopAndDestroy(&file);
	return state;
}

static void TestL() {
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	TVolumeInfo volume;
	User::LeaveIfError(fs.Volume(volume, EDriveC));
	TMemoryInfoV1Buf memory;
	User::LeaveIfError(UserHal::MemoryInfo(memory));
	RDebug::Printf("Power test free C %u RAM %d", I64LOW(volume.iFree), memory().iFreeRamInBytes);

	TPowerState state = CheckStorageL(fs, _L("C:\\simba-power-test.dat"));
	TInt r = fs.Volume(volume, EDriveE);
	if (r == KErrNone) {
		if (CheckStorageL(fs, _L("E:\\simba-power-test.dat")) != state)
			User::Leave(KErrCorrupt);
		if (state != EPwActive)
			User::LeaveIfError(fs.FinaliseDrive(EDriveE, RFs::EFinal_RW));
		RDebug::Printf("Power test SD OK");
	} else if (r != KErrNotReady) {
		User::Leave(r);
	}
	CleanupStack::PopAndDestroy(&fs);
	if (state == EPwActive) {
		RDebug::Printf("Power test cold boot OK");
		return;
	}
	User::LeaveIfError(Power::EnableWakeupEvents(state));
	RDebug::Printf("Power test request %d", state);
	User::LeaveIfError(Power::PowerDown());
	User::Leave(KErrGeneral);
}

GLDEF_C TInt E32Main() {
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	if (r != KErrNone)
		RDebug::Printf("Power test FAIL %d", r);
	return r;
}
