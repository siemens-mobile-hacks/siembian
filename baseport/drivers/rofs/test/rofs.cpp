#include <d32locd.h>
#include <e32debug.h>
#include <f32file.h>

static void CheckVolumeL(TDes8& aData) {
	TBusLocalDrive drive;
	TBool changed = EFalse;
	User::LeaveIfError(drive.Connect(2, changed));
	CleanupClosePushL(drive);
	TPckgBuf<TLocalDriveCapsV2> caps;
	User::LeaveIfError(drive.Caps(caps));
	if (caps().iSize != 0x25FE800 || !(caps().iMediaAtt & KMediaAttWriteProtected))
		User::Leave(KErrCorrupt);

	TInt size = I64LOW(caps().iSize);
	TUint32 crc = 0xFFFFFFFF;
	for (TInt pos = 0; pos < size;) {
		TInt length = Min(size - pos, aData.MaxLength());
		User::LeaveIfError(drive.Read(pos, length, aData));
		if (aData.Length() != length)
			User::Leave(KErrUnderflow);
		Mem::Crc32(crc, aData.Ptr(), length);
		pos += length;
	}
	RDebug::Print(_L("ROFS volume CRC32 %08x"), ~crc);
	if (~crc != 0x204DBE0C)
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(&drive);
}

static void CheckFileL(RFs& aFs, TDes8& aData, const TDesC& aName, TUint32 aExpected) {
	RFile file;
	User::LeaveIfError(file.Open(aFs, aName, EFileRead));
	CleanupClosePushL(file);
	TUint32 crc = 0xFFFFFFFF;
	for (;;) {
		User::LeaveIfError(file.Read(aData));
		if (!aData.Length())
			break;
		Mem::Crc32(crc, aData.Ptr(), aData.Length());
	}
	RDebug::Print(_L("ROFS %S CRC32 %08x"), &aName, ~crc);
	if (~crc != aExpected || aFs.IsFileInRom(aName))
		User::Leave(KErrCorrupt);
	CleanupStack::PopAndDestroy(&file);
}

static void CheckRamDriveL(RFs& aFs) {
	TDriveInfo drive;
	User::LeaveIfError(aFs.Drive(drive, EDriveD));
	if (drive.iType != EMediaRam)
		User::Leave(KErrCorrupt);

	TFileName name;
	RFile file;
	User::LeaveIfError(file.Temp(aFs, _L("D:\\"), name, EFileWrite));
	CleanupClosePushL(file);
	_LIT8(KData, "#!AMR\n");
	User::LeaveIfError(file.Write(KData));
	TBuf8<6> data;
	User::LeaveIfError(file.Read(0, data));
	CleanupStack::PopAndDestroy(&file);
	User::LeaveIfError(aFs.Delete(name));
	if (data != KData)
		User::Leave(KErrCorrupt);
}

static void TestL() {
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	CheckRamDriveL(fs);
	TFullName name;
	User::LeaveIfError(fs.FileSystemName(name, EDriveZ));
	RDebug::Print(_L("ROFS Z: %S"), &name);
	TVolumeInfo volume;
	User::LeaveIfError(fs.Volume(volume, EDriveC));
	RDebug::Print(_L("ROFS C: size %u free %u"), I64LOW(volume.iSize), I64LOW(volume.iFree));
	if (name.CompareF(_L("Composite")) || !fs.IsFileInRom(_L("Z:\\sys\\bin\\ekern.exe")))
		User::Leave(KErrNotFound);
	HBufC8* buffer = HBufC8::NewLC(32769);
	TPtr8 data = buffer->Des();
	CheckFileL(fs, data, _L("Z:\\sys\\bin\\midp2.exe"), 0xC3C0EF8B);
	CheckFileL(fs, data, _L("Z:\\sys\\bin\\WebCore.dll"), 0xD2F7189E);
	CheckFileL(fs, data, _L("Z:\\System\\Data\\Wsini.ini"), 0x072E056A);
	CheckVolumeL(data);
	CleanupStack::PopAndDestroy(2, &fs);
}

GLDEF_C TInt E32Main() {
	RDebug::Printf("ROFS test start");
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, TestL());
	delete cleanup;
	if (r == KErrNone)
		RDebug::Printf("ROFS PASS");
	else
		RDebug::Printf("ROFS FAIL %d", r);
	return r;
}
