#include <d32locd.h>
#include <f32file.h>
#include <rofs.h>
#include "tap.h"

_LIT(KExpectedCrc, "Z:\\tests\\rofs.crc");
_LIT(KRomFile, "Z:\\sys\\bin\\ekern.exe");
_LIT(KRofsFile, "Z:\\System\\Data\\Wsini.ini");
const TInt KRofsDrive = 2;
const TInt KUnalignedBlock = 32769;

static TInt ReadExpectedCrc(RFs& aFs, TUint32& aCrc) {
	RFile file;
	TInt r = file.Open(aFs, KExpectedCrc, EFileRead);
	if (r != KErrNone)
		return r;
	TBuf8<8> text;
	r = file.Read(text);
	file.Close();
	if (r != KErrNone)
		return r;
	return TLex8(text).Val(aCrc, EHex);
}

static TInt ReadVolumeCrc(TBusLocalDrive& aDrive, TInt aSize, TDes8& aBuffer, TUint32& aCrc) {
	aCrc = 0xFFFFFFFF;
	for (TInt position = 0; position < aSize; position += aBuffer.Length()) {
		TInt r = aDrive.Read(position, Min(aSize - position, aBuffer.MaxLength()), aBuffer);
		if (r != KErrNone)
			return r;
		if (!aBuffer.Length())
			return KErrUnderflow;
		Mem::Crc32(aCrc, aBuffer.Ptr(), aBuffer.Length());
	}
	aCrc = ~aCrc;
	return KErrNone;
}

static void TestFiles(RFs& aFs) {
	TFullName fileSystem;
	Tap::Equal(aFs.FileSystemName(fileSystem, EDriveZ), KErrNone, "read the file system of Z:");
	TBuf8<KMaxFullName> name;
	name.Copy(fileSystem);
	Tap::Equal(name, _L8("Composite"), "Z: joins the ROM and the compressed volume");
	Tap::Check(aFs.IsFileInRom(KRomFile) != NULL, "the kernel runs in place");
	RFile file;
	TInt r = file.Open(aFs, KRofsFile, EFileRead);
	Tap::Equal(r, KErrNone, "open a file of the compressed volume");
	Tap::Check(!aFs.IsFileInRom(KRofsFile), "this file is not in the ROM");
	file.Close();
}

// The file system reads the directory in place, which saves its copy in RAM.
static void TestDirectory(TBusLocalDrive& aDrive) {
	TPckgBuf<TRofsHeader> header;
	Tap::Equal(aDrive.Read(0, sizeof(TRofsHeader), header), KErrNone, "read the header of the volume");
	Tap::Equal(aDrive.Read(header().iMaxImageSize, sizeof(TRofsHeader), header), KErrNone, "read the extension header");
	TLocalDriveMapping mapping;
	mapping.iPos = header().iDirTreeOffset;
	mapping.iLength = header().iDirTreeSize;
	mapping.iAddress = NULL;
	Tap::Equal(aDrive.ControlIO(KLocalDriveControlMap, &mapping, NULL), KErrNone, "the directory tree is mapped");
	mapping.iPos = header().iDirFileEntriesOffset;
	mapping.iLength = header().iDirFileEntriesSize;
	Tap::Equal(aDrive.ControlIO(KLocalDriveControlMap, &mapping, NULL), KErrNone, "the file entries are mapped");
	TBuf8<sizeof(TRofsEntry)> entry;
	Tap::Equal(aDrive.Read(mapping.iPos, sizeof(TRofsEntry), entry), KErrNone, "read the first file entry");
	Tap::Check(mapping.iAddress && entry == TPtrC8(mapping.iAddress, sizeof(TRofsEntry)),
		"the mapped entry is the same");
}

static void TestVolume(RFs& aFs, TDes8& aBuffer) {
	TBusLocalDrive drive;
	TBool changed;
	TInt r = drive.Connect(KRofsDrive, changed);
	Tap::Equal(r, KErrNone, "open the compressed volume");
	if (r != KErrNone)
		return;
	TPckgBuf<TLocalDriveCapsV2> caps;
	Tap::Equal(drive.Caps(caps), KErrNone, "read the capabilities of the volume");
	Tap::Check(caps().iMediaAtt & KMediaAttWriteProtected, "the volume is read only");

	TUint32 expected = 0;
	Tap::Equal(ReadExpectedCrc(aFs, expected), KErrNone, "read the expected checksum");
	TUint32 crc;
	Tap::Equal(ReadVolumeCrc(drive, I64LOW(caps().iSize), aBuffer, crc), KErrNone, "read the volume in unaligned blocks");
	Tap::Equal(crc, expected, "every block unpacks to the original data");
	TestDirectory(drive);
	drive.Close();
}

GLDEF_C TInt E32Main() {
	RFs fs;
	TInt r = fs.Connect();
	RBuf8 buffer;
	if (r == KErrNone)
		r = buffer.Create(KUnalignedBlock);
	Tap::Equal(r, KErrNone, "connect to the file server");
	if (r != KErrNone)
		return Tap::Finish();
	TestFiles(fs);
	TestVolume(fs, buffer);
	buffer.Close();
	fs.Close();
	return Tap::Finish();
}
