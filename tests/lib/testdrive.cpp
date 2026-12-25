#include "testdrive.h"

TInt TestDrive::Mount(RFs& aFs, const TDesC& aFileSystemFile, const TDesC& aFileSystem, TDriveNumber aDrive) {
	TInt r = aFs.AddFileSystem(aFileSystemFile);
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	return aFs.MountFileSystem(aFileSystem, aDrive);
}

TInt TestDrive::Format(RFs& aFs, const TDesC& aDrive) {
	RFormat format;
	TInt remaining;
	TInt r = format.Open(aFs, aDrive, EQuickFormat, remaining);
	while (r == KErrNone && remaining)
		r = format.Next(remaining);
	format.Close();
	return r;
}

TInt TestDrive::WriteFile(RFs& aFs, const TDesC& aName, const TDesC8& aData) {
	RFile file;
	TInt r = file.Replace(aFs, aName, EFileWrite);
	if (r != KErrNone)
		return r;
	r = file.Write(aData);
	if (r == KErrNone)
		r = file.Flush();
	file.Close();
	return r;
}

TInt TestDrive::ReadFile(RFs& aFs, const TDesC& aName, TDes8& aData) {
	RFile file;
	TInt r = file.Open(aFs, aName, EFileRead);
	if (r != KErrNone)
		return r;
	r = file.Read(aData);
	file.Close();
	return r;
}

TBool TestDrive::Contains(RFs& aFs, const TDesC& aName, const TDesC8& aData) {
	TBuf8<64> data;
	return ReadFile(aFs, aName, data) == KErrNone && data == aData;
}
