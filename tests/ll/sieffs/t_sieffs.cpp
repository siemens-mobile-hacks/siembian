#include <e32base.h>
#include "hostlink.h"
#include "tap.h"
#include "testdrive.h"

_LIT(KRoot, "F:\\");
_LIT(KTarget, "F:\\target.txt");
_LIT(KSource, "F:\\source.txt");
_LIT(KDirectory, "F:\\dir\\");
_LIT(KLongerDirectory, "F:\\directory-with-long-name\\");
_LIT8(KOldData, "old contents");
_LIT8(KNewData, "new");
const TInt KBigFileSize = 100000;
const TInt KLongLeaf = 239;
const TUint KLongLeafCharacter = 0x4E00;

static TInt Remount(RFs& aFs) {
	TInt r = aFs.DismountFileSystem(_L("SieFfs"), EDriveF);
	return r == KErrNone ? aFs.MountFileSystem(_L("SieFfs"), EDriveF) : r;
}

static TInt CountEntries(RFs& aFs, const TDesC& aPattern) {
	CDir* entries = NULL;
	TInt r = aFs.GetDir(aPattern, KEntryAttMaskSupported, ESortNone, entries);
	if (r != KErrNone)
		return r;
	TInt count = entries->Count();
	delete entries;
	return count;
}

static void TestReplace(RFs& aFs) {
	Tap::Equal(TestDrive::WriteFile(aFs, KTarget, KOldData), KErrNone, "write the target file");
	Tap::Equal(TestDrive::WriteFile(aFs, KSource, KNewData), KErrNone, "write the source file");
	Tap::Equal(aFs.Rename(KSource, KTarget), KErrAlreadyExists, "a rename does not overwrite a file");
	Tap::Check(TestDrive::Contains(aFs, KTarget, KOldData), "the refused rename keeps the target");
	Tap::Equal(aFs.Replace(KSource, KTarget), KErrNone, "replace the target");
	Tap::Check(TestDrive::Contains(aFs, KTarget, KNewData), "the target has the new contents");
	Tap::Equal(CountEntries(aFs, _L("F:\\*")), 1, "the replacement leaves no other file");
	Tap::Equal(Remount(aFs), KErrNone, "mount the volume again");
	Tap::Check(TestDrive::Contains(aFs, KTarget, KNewData), "the new contents survive the mount");
	Tap::Equal(CountEntries(aFs, _L("F:\\*")), 1, "the source stays removed after the mount");
}

// The writes are longer than the copy buffer of the file system and start inside its pieces.
static void TestBigFile(RFs& aFs) {
	HBufC8* data = HBufC8::New(KBigFileSize);
	HBufC8* received = HBufC8::New(KBigFileSize);
	Tap::Check(data && received, "allocate the buffers");
	if (!data || !received) {
		delete data;
		delete received;
		return;
	}
	TPtr8 contents = data->Des();
	for (TInt i = 0; i < KBigFileSize; ++i)
		contents.Append(static_cast<TUint8>(i ^ (i >> 8)));
	RFile file;
	Tap::Equal(file.Replace(aFs, _L("F:\\big.bin"), EFileWrite), KErrNone, "create a big file");
	TInt written = file.Write(contents);
	const TInt KPatchOffset = 5001;
	const TInt KPatchLength = 9000;
	TPtr8 patch = contents.MidTPtr(KPatchOffset, KPatchLength);
	patch.Fill('x');
	TInt patched = file.Write(KPatchOffset, patch);
	file.Close();
	Tap::Equal(written, KErrNone, "write the big file");
	Tap::Equal(patched, KErrNone, "overwrite its middle");
	Tap::Equal(Remount(aFs), KErrNone, "mount the volume with the big file");
	TPtr8 receivedData = received->Des();
	Tap::Equal(TestDrive::ReadFile(aFs, _L("F:\\big.bin"), receivedData), KErrNone, "read the big file");
	Tap::Check(receivedData == contents, "the big file has the written contents");
	delete data;
	delete received;
}

static void TestReadOnlyFile(RFs& aFs) {
	Tap::Equal(TestDrive::WriteFile(aFs, KSource, KOldData), KErrNone, "write a file to protect");
	Tap::Equal(aFs.SetAtt(KSource, KEntryAttReadOnly, 0), KErrNone, "make it read-only");
	RFile file;
	Tap::Equal(file.Open(aFs, KSource, EFileWrite), KErrAccessDenied, "a read-only file does not open for writing");
	file.Close();
	Tap::Equal(file.Replace(aFs, KSource, EFileWrite), KErrAccessDenied, "a read-only file is not replaced");
	file.Close();
	Tap::Check(TestDrive::Contains(aFs, KSource, KOldData), "the read-only file keeps its contents");
	Tap::Equal(aFs.SetAtt(KSource, 0, KEntryAttReadOnly), KErrNone, "make it writable again");
	Tap::Equal(aFs.Delete(KSource), KErrNone, "delete the writable file");
}

// A renamed parent can make the path of a file longer than a file name can be.
static void TestLongPath(RFs& aFs) {
	TBuf<KLongLeaf> leaf;
	leaf.Fill(KLongLeafCharacter, KLongLeaf);
	TFileName name(KDirectory);
	name.Append(leaf);
	Tap::Equal(aFs.MkDir(KDirectory), KErrNone, "make a directory");
	Tap::Equal(TestDrive::WriteFile(aFs, name, KNewData), KErrNone, "write a file with a long name");
	Tap::Equal(CountEntries(aFs, _L("F:\\dir\\*")), 1, "list the long name");
	Tap::Equal(aFs.Rename(KDirectory, KLongerDirectory), KErrNone, "give the directory a longer name");
	Tap::Equal(CountEntries(aFs, _L("F:\\directory-with-long-name\\*")), KErrBadName, "a too long path is refused");
	Tap::Equal(aFs.Rename(KLongerDirectory, KDirectory), KErrNone, "give the directory its old name");
	Tap::Check(TestDrive::Contains(aFs, name, KNewData), "the file is still there");
	Tap::Equal(aFs.RmDir(KDirectory), KErrInUse, "a directory with a file cannot be removed");
	Tap::Equal(aFs.Delete(name), KErrNone, "delete the file");
	Tap::Equal(aFs.RmDir(KDirectory), KErrNone, "remove the empty directory");
}

GLDEF_C TInt E32Main() {
	if (!HostLink::IsEmulator()) {
		Tap::Skip("SieFFS", "erases a part of the flash, so it only runs in the emulator");
		return Tap::Finish();
	}
	CTrapCleanup* cleanup = CTrapCleanup::New();
	RFs fs;
	Tap::Equal(fs.Connect(), KErrNone, "connect to the file server");
	TInt r = TestDrive::Mount(fs, _L("sieffs"), _L("SieFfs"), EDriveF);
	if (HostLink::StartsFromFlash()) {
		Tap::Equal(r, KErrCorrupt, "the volumes of the phone's firmware are not mounted");
		r = TestDrive::Format(fs, KRoot);
		Tap::Equal(r, KErrNone, "format the volume");
		if (r == KErrNone) {
			TestReplace(fs);
			TestReadOnlyFile(fs);
			TestBigFile(fs);
			TestLongPath(fs);
		}
	} else {
		Tap::Equal(r, KErrNotSupported, "a ROM in RAM leaves the flash to the phone's firmware");
	}
	fs.Close();
	delete cleanup;
	return Tap::Finish();
}
