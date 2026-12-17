#include <e32debug.h>
#include <e32power.h>
#include <e32hal.h>
#include <f32file.h>
#include "../../drivers/isi/test/isc.h"

_LIT8(KRestart, "Simba warm restart");
_LIT8(KOff, "Simba power off");

static TPowerState CheckStorageL(RFs& aFs, const TDesC& aPath) {
	RFile file;
	TInt r = file.Create(aFs, aPath, EFileWrite);
	if (r == KErrNone) {
		CleanupClosePushL(file);
		User::LeaveIfError(file.Write(KRestart));
		User::LeaveIfError(file.Flush());
		CleanupStack::PopAndDestroy(&file);
		return EPwRestart;
	}
	if (r != KErrAlreadyExists)
		User::Leave(r);

	User::LeaveIfError(file.Open(aFs, aPath, EFileRead));
	CleanupClosePushL(file);
	TBuf8<32> data;
	User::LeaveIfError(file.Read(data));
	CleanupStack::PopAndDestroy(&file);
	if (data == KOff)
		return EPwActive;
	if (data != KRestart)
		User::Leave(KErrCorrupt);

	TFileName pending(aPath);
	pending.Append(_L(".new"));
	User::LeaveIfError(file.Create(aFs, pending, EFileWrite));
	CleanupClosePushL(file);
	User::LeaveIfError(file.SetSize(KOff().Length()));
	User::LeaveIfError(file.Write(0, KOff));
	User::LeaveIfError(file.Flush());
	CleanupStack::PopAndDestroy(&file);
	if (aFs.Rename(pending, aPath) != KErrAlreadyExists)
		User::Leave(KErrCorrupt);
	User::LeaveIfError(aFs.Replace(pending, aPath));
	TEntry entry;
	if (aFs.Entry(pending, entry) != KErrNotFound)
		User::Leave(KErrCorrupt);
	return EPwOff;
}

static void CheckModemPowerOffL() {
	_LIT8(KPowerOff, "\x00\x00\x6c\x15\x06\x00\x00\x07\x01\x03\x00\x00");
	_LIT8(KAccepted, "\x00\x6c\x00\x15\x06\x00\x07\x00\x01\x66\x00\x00");
	_LIT8(KSync, "\x00\x00\x6c\x15\x06\x00\x00\x07\x02\x12\x00\x00");
	_LIT8(KRejected, "\x00\x6c\x00\x15\x06\x00\x07\x00\x02\x75\x02\x00");
	_LIT8(KReady, "\x00\x6c\x00\x15\x06\x00\x07\x00\x02\x75\x00\x00");
	_LIT8(KNormal, "\x00\x00\x6c\x15\x06\x00\x00\x08\x03\x01\x01\x00");
	_LIT8(KBusy, "\x00\x6c\x00\x15\x06\x00\x08\x00\x03\x64\x02\x00");
	_LIT8(KChanged, "\x00\x6c\x00\x15\x06\x00\x08\x00\x03\x64\x00\x00");

	RIscTest channel;
	User::LeaveIfError(channel.Open(7));
	CleanupClosePushL(channel);
	User::LeaveIfError(channel.Exchange(KPowerOff, KAccepted));
	RIscTest other;
	User::LeaveIfError(other.Open(8));
	CleanupClosePushL(other);
	User::LeaveIfError(other.Exchange(KNormal, KBusy));
	User::LeaveIfError(channel.DoControl(15));
	User::LeaveIfError(other.Exchange(KNormal, KChanged));
	User::LeaveIfError(channel.Attach(7));
	User::LeaveIfError(channel.Exchange(KSync, KRejected));
	User::LeaveIfError(Power::EnableWakeupEvents(EPwStandby));
	User::LeaveIfError(Power::PowerDown());

	User::LeaveIfError(channel.Exchange(KPowerOff, KAccepted));
	User::LeaveIfError(channel.Exchange(KSync, KReady));
	User::LeaveIfError(other.Exchange(KNormal, KBusy));
	User::LeaveIfError(channel.DoControl(15));
	User::LeaveIfError(Power::EnableWakeupEvents(EPwStandby));
	User::LeaveIfError(Power::PowerDown());
	User::LeaveIfError(other.Exchange(KNormal, KChanged));
	CleanupStack::PopAndDestroy(&other);

	User::LeaveIfError(channel.Attach(7));
	User::LeaveIfError(channel.Exchange(KPowerOff, KAccepted));
	User::LeaveIfError(channel.Exchange(KSync, KReady));
	User::LeaveIfError(Power::EnableWakeupEvents(EPwStandby));
	Power::DisableWakeupEvents();
	User::LeaveIfError(channel.Exchange(KSync, KRejected));
	User::LeaveIfError(Power::EnableWakeupEvents(EPwStandby));
	User::LeaveIfError(Power::PowerDown());

	User::LeaveIfError(channel.Exchange(KPowerOff, KAccepted));
	User::LeaveIfError(channel.Exchange(KSync, KReady));
	User::LeaveIfError(Power::EnableWakeupEvents(EPwStandby));
	RDebug::Printf("Power test MTC shutdown");
	User::LeaveIfError(Power::PowerDown());
	User::Leave(KErrGeneral);
}

static TUint32 ReadTime(TTime& aTime) {
	TUint32 frame;
	do {
		frame = User::NTickCount();
		aTime.UniversalTime();
	} while (frame != User::NTickCount());
	return frame;
}

static void CheckFrameClockL() {
	TTime start;
	TTime end;
	TUint32 first = ReadTime(start);
	User::After(3000000);
	TUint32 frames = ReadTime(end) - first;
	TInt64 elapsed = end.MicroSecondsFrom(start).Int64();
	RDebug::Printf("Power test frame clock %u frames %d us", frames, TInt(elapsed));
	TInt64 error = elapsed * 13 - TInt64(frames) * 60000;
	if (frames < 649 || frames > 670 || error < -13 || error > 13)
		User::Leave(KErrCorrupt);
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
		User::LeaveIfError(fs.FinaliseDrive(EDriveE, RFs::EFinal_RW));
		RDebug::Printf("Power test SD OK");
	} else if (r != KErrNotReady) {
		User::Leave(r);
	}
	CleanupStack::PopAndDestroy(&fs);
	if (state == EPwActive) {
		RDebug::Printf("Power test cold boot OK");
		CheckFrameClockL();
		CheckModemPowerOffL();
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
