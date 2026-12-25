#ifndef __TESTDRIVE_H__
#define __TESTDRIVE_H__

#include <f32file.h>

// A drive that tests/rom/estart.txt leaves unmounted.
class TestDrive {
public:
	static TInt Mount(RFs& aFs, const TDesC& aFileSystemFile, const TDesC& aFileSystem, TDriveNumber aDrive);
	static TInt Format(RFs& aFs, const TDesC& aDrive);
	static TInt WriteFile(RFs& aFs, const TDesC& aName, const TDesC8& aData);
	static TInt ReadFile(RFs& aFs, const TDesC& aName, TDes8& aData);
	static TBool Contains(RFs& aFs, const TDesC& aName, const TDesC8& aData);
};

#endif
