#include <f32fsys.h>
#include <f32ver.h>
#include <e32svr.h>
extern "C" {
#include "replace.h"
}

// The Siemens FFS of the phone firmware as a Symbian file system, on sieffs (third_party/sieffs), over a local
// drive that gives the flash as it is (a write programs, a format erases a block). The volume has its own name, so
// what the firmware's volumes left in the drive is no part of it. Such a drive, or one of another block size, mounts
// with KErrCorrupt, by which ESTART formats it; a volume that is ours but does not mount gives another error and is
// kept.
_LIT(KSieFfsName, "SieFfs");
const char KVolumeName[] = "FFS_C";
// The index takes 3/4 of its slots: 256 slots a block hold what the EL71's own volume keeps in a block (about 180
// records)
const TInt KIndexSlotsPerBlock = 256;
const TInt KMinIndexSlots = 32768;
const TInt KDefaultChunkSize = 2048;
const TInt KCopySize = 4096;
// sieffs reads its records a few bytes at a time, and each local drive request costs tens of microseconds
const TInt KCachePageSize = 4096;
const TInt KCachePages = 32;
// The header of an ELKA block is in its last 32 bytes. The headers of a volume are looked for at the ends of the
// smallest block a flash can have
const TInt KBlockHeaderSize = 32;
const TInt KHeaderScanStep = 0x10000;
// KEntryAttModified of F32's private headers: in a set mask it asks for the time to be set, in a file's
// attributes it marks changes to flush
const TUint KAttModified = 0x20000000;
const TUint KChangeableAttributes = KEntryAttReadOnly | KEntryAttHidden | KEntryAttSystem | KEntryAttArchive;

// sieffs is plain C; the user library has no strlen, memcmp or memchr
extern "C" unsigned int strlen(const char* aString) {
	return User::StringLength(reinterpret_cast<const TUint8*>(aString));
}

extern "C" int memcmp(const void* aLeft, const void* aRight, unsigned int aLength) {
	return Mem::Compare(static_cast<const TUint8*>(aLeft), aLength, static_cast<const TUint8*>(aRight), aLength);
}

extern "C" void* memchr(const void* aBuffer, int aByte, unsigned int aLength) {
	const TUint8* bytes = static_cast<const TUint8*>(aBuffer);
	TInt pos = TPtrC8(bytes, aLength).Locate(static_cast<TUint8>(aByte));
	return pos == KErrNotFound ? NULL : const_cast<TUint8*>(bytes + pos);
}

static TInt SymbianError(TInt aSieffsError) {
	switch (aSieffsError) {
		case SIEFFS_OK:
			return KErrNone;
		case SIEFFS_ERR_NOENT:
			return KErrNotFound;
		case SIEFFS_ERR_EXIST:
			return KErrAlreadyExists;
		case SIEFFS_ERR_NOTDIR:
			return KErrPathNotFound;
		case SIEFFS_ERR_ISDIR:
		case SIEFFS_ERR_ROFS:
			return KErrAccessDenied;
		case SIEFFS_ERR_BUSY:
		case SIEFFS_ERR_NOTEMPTY:
			return KErrInUse;
		case SIEFFS_ERR_NOSPC:
			return KErrDiskFull;
		case SIEFFS_ERR_INVAL:
		case SIEFFS_ERR_NAMETOOLONG:
			return KErrBadName;
		case SIEFFS_ERR_TOOBIG:
			return KErrTooBig;
		case SIEFFS_ERR_OVERFLOW:
			return KErrNoMemory;
		case SIEFFS_ERR_RANGE:
			return KErrArgument;
		case SIEFFS_ERR_IO:
			return KErrGeneral;
		default:
			return KErrCorrupt;
	}
}

enum TBlockState {
	EBlockFormatted = 0xFFFFFFF0,
	EBlockReclaimed = 0xFFFFFFC0
};

struct TBlockHeader {
	TUint8 iName[8];
	TUint32 iEraseCount;
	TUint32 iState;
};
__ASSERT_COMPILE(sizeof(TBlockHeader) == 16);

static void LeaveIfSieffsError(TInt aSieffsError) {
	User::LeaveIfError(SymbianError(aSieffsError < 0 ? aSieffsError : SIEFFS_OK));
}

// F32 names a file "\DIR\FILE" and a directory "\DIR\" in UTF-16; sieffs takes "/DIR/FILE" and "/DIR" in UTF-8
typedef TBuf8<SIEFFS_PATH_MAX> TSieffsPath;

static void ToSieffsPath(const TDesC& aName, TSieffsPath& aPath) {
	aPath.Zero();
	for (TInt i = 0; i < aName.Length(); ++i) {
		TUint c = aName[i];
		if (c == '\\')
			c = '/';
		if (!c || (c == '/' && aPath.Length() && aPath[aPath.Length() - 1] == '/'))
			User::Leave(KErrBadName);
		TBool pair = c >= 0xD800 && c < 0xDC00 && i + 1 < aName.Length() && aName[i + 1] >= 0xDC00 &&
			aName[i + 1] < 0xE000;
		if (pair)
			c = 0x10000 + ((c - 0xD800) << 10) + (aName[++i] - 0xDC00);
		if (aPath.MaxLength() - aPath.Length() < 5)
			User::Leave(KErrBadName);
		if (c < 0x80) {
			aPath.Append(c);
		} else if (c < 0x800) {
			aPath.Append(0xC0 | (c >> 6));
			aPath.Append(0x80 | (c & 0x3F));
		} else if (c < 0x10000) {
			aPath.Append(0xE0 | (c >> 12));
			aPath.Append(0x80 | ((c >> 6) & 0x3F));
			aPath.Append(0x80 | (c & 0x3F));
		} else {
			aPath.Append(0xF0 | (c >> 18));
			aPath.Append(0x80 | ((c >> 12) & 0x3F));
			aPath.Append(0x80 | ((c >> 6) & 0x3F));
			aPath.Append(0x80 | (c & 0x3F));
		}
	}
	if (aPath.Length() > 1 && aPath[aPath.Length() - 1] == '/')
		aPath.SetLength(aPath.Length() - 1);
	if (aPath.Length() == 0)
		aPath.Append('/');
	if (aPath == _L8(REPLACE_LOG) || aPath == _L8(REPLACE_BACKUP))
		User::Leave(KErrAccessDenied);
	aPath.ZeroTerminate();
}

// A missing name is KErrNotFound in a directory that exists and KErrPathNotFound under one that does not
static void LeaveIfPathError(sieffs_volume_t& aVolume, TInt aSieffsError, const TSieffsPath& aPath) {
	if (aSieffsError != SIEFFS_ERR_NOENT) {
		LeaveIfSieffsError(aSieffsError);
		return;
	}
	TSieffsPath parent(aPath.Left(Max(aPath.LocateReverse('/'), 1)));
	parent.ZeroTerminate();
	sieffs_stat_t st;
	User::Leave(sieffs_stat(&aVolume, reinterpret_cast<const char*>(parent.Ptr()), &st) == SIEFFS_OK ? KErrNotFound :
		KErrPathNotFound);
}

// sieffs gives well-formed UTF-8
static void FromUtf8(const char* aUtf8, TDes& aName) {
	aName.Zero();
	const TUint8* p = reinterpret_cast<const TUint8*>(aUtf8);
	while (*p != 0 && aName.Length() < aName.MaxLength()) {
		TUint c = *p++;
		TInt continuation = 0;
		if (c >= 0xF0) {
			c &= 0x07;
			continuation = 3;
		} else if (c >= 0xE0) {
			c &= 0x0F;
			continuation = 2;
		} else if (c >= 0xC0) {
			c &= 0x1F;
			continuation = 1;
		}
		for (; continuation > 0 && *p != 0; --continuation)
			c = (c << 6) | (*p++ & 0x3F);
		if (c < 0x10000) {
			aName.Append(c);
		} else if (aName.Length() + 2 <= aName.MaxLength()) {
			aName.Append(0xD800 | ((c - 0x10000) >> 10));
			aName.Append(0xDC00 | ((c - 0x10000) & 0x3FF));
		} else {
			break;
		}
	}
}

// As on FAT, where a name also matches by its DOS name: a name without a dot matches "*.*" and "NAME.*"
static TBool NameMatches(const TDesC& aName, const TDesC& aPattern) {
	if (aName.MatchF(aPattern) != KErrNotFound)
		return ETrue;
	if (aName.Locate('.') != KErrNotFound || aName.Length() == KMaxFileName)
		return EFalse;
	TFileName dotted(aName);
	dotted.Append('.');
	return dotted.MatchF(aPattern) != KErrNotFound;
}

// The UIDs a file starts with, as FAT reads them: none when the file is shorter or their checksum is wrong
static void ReadUidsL(sieffs_volume_t& aVolume, const TSieffsPath& aPath, TEntry& aEntry) {
	aEntry.iType = TUidType();
	if ((aEntry.iAtt & KEntryAttDir) || aEntry.iSize < (TInt) sizeof(TCheckedUid))
		return;
	sieffs_file_t file;
	LeaveIfSieffsError(sieffs_open(&aVolume, reinterpret_cast<const char*>(aPath.Ptr()), SIEFFS_O_RDONLY, NULL, &file));
	TBuf8<sizeof(TCheckedUid)> uids;
	TInt r = sieffs_read(&file, const_cast<TUint8*>(uids.Ptr()), uids.MaxLength());
	sieffs_close(&file);
	LeaveIfSieffsError(r);
	uids.SetLength(r);
	if (uids.Length() == uids.MaxLength())
		aEntry.iType = TCheckedUid(uids).UidType();
}

static TBool UidsMatch(const TUidType& aWanted, const TUidType& aUids) {
	for (TInt i = 0; i < KMaxCheckedUid; ++i) {
		if (aWanted[i] != KNullUid && aWanted[i] != aUids[i])
			return EFalse;
	}
	return ETrue;
}

static TUint32 FatTime(const TTime& aTime) {
	TDateTime t = aTime.DateTime();
	return sieffs_fat_time(t.Year(), t.Month() + 1, t.Day() + 1, t.Hour(), t.Minute(), t.Second());
}

// A time the flash holds that is no date (month 0, hour 31) reads as the FAT epoch
static TTime SymbianTime(TUint32 aFatTime) {
	TInt year = ((aFatTime >> 25) & 0x7F) + 1980;
	TInt month = ((aFatTime >> 21) & 0x0F) - 1;
	TInt day = ((aFatTime >> 16) & 0x1F) - 1;
	TInt hour = (aFatTime >> 11) & 0x1F;
	TInt minute = (aFatTime >> 5) & 0x3F;
	TInt second = (aFatTime & 0x1F) * 2;
	TDateTime t;
	if (month < 0 || day < 0 || t.Set(year, TMonth(month), day, hour, minute, second, 0) != KErrNone)
		return TTime(TDateTime(1980, EJanuary, 0, 0, 0, 0, 0));
	return TTime(t);
}

// The pages of the flash read last. Only this mount writes the volume, so a program or an erase drops the pages
// it touches and what is cached stays what the flash holds.
class TFlashCache {
public:
	TFlashCache();
	TInt Read(CProxyDrive& aDrive, TUint32 aOffset, TUint8* aBuffer, TUint32 aLength);
	void Drop(TUint32 aOffset, TUint32 aLength);
private:
	struct TPage {
		TBool iValid;
		TUint32 iOffset;
		TUint32 iLastUse;
	};
	TInt PageFor(CProxyDrive& aDrive, TUint32 aOffset);
private:
	TPage iPages[KCachePages];
	TUint8 iData[KCachePages][KCachePageSize];
	TUint32 iUseCount;
};

class CSieFfsMountCB : public CLocDrvMountCB {
public:
	~CSieFfsMountCB();
	sieffs_volume_t& Volume();
	void StampClock();
	void SetUpVolumeL();
	void FormatL();
	void MountL(TBool aForceMount);
	TInt ReMount();
	void Dismounted();
	void VolumeL(TVolumeInfo& aVolume) const;
	void SetVolumeL(TDes& aName);
	void MkDirL(const TDesC& aName);
	void RmDirL(const TDesC& aName);
	void DeleteL(const TDesC& aName);
	void RenameL(const TDesC& aOldName, const TDesC& aNewName);
	void ReplaceL(const TDesC& aOldName, const TDesC& aNewName);
	void EntryL(const TDesC& aName, TEntry& aEntry) const;
	void SetEntryL(const TDesC& aName, const TTime& aTime, TUint aSetAttMask, TUint aClearAttMask);
	void FileOpenL(const TDesC& aName, TUint aMode, TFileOpen aOpen, CFileCB* aFile);
	void DirOpenL(const TDesC& aName, CDirCB* aDir);
	void RawReadL(TInt64 aPos, TInt aLength, const TAny* aTrg, TInt aOffset, const RMessagePtr2& aMessage) const;
	void RawWriteL(TInt64 aPos, TInt aLength, const TAny* aSrc, TInt aOffset, const RMessagePtr2& aMessage);
	void GetShortNameL(const TDesC& aLongName, TDes& aShortName);
	void GetLongNameL(const TDesC& aShortName, TDes& aLongName);
	void ReadSectionL(const TDesC& aName, TInt aPos, TAny* aTrg, TInt aLength, const RMessagePtr2& aMessage);
private:
	TBool HasBlockHeaderL(TUint32 aEnd);
	TBool HasVolumeL();
	TInt MountVolume();
	static int FlashRead(sieffs_flash_t* aFlash, uint32_t aOffset, void* aBuffer, uint32_t aLength);
	static int FlashProgram(sieffs_flash_t* aFlash, uint32_t aOffset, const void* aBuffer, uint32_t aLength);
	static int FlashErase(sieffs_flash_t* aFlash, uint32_t aBlock);
private:
	sieffs_volume_t iVolume;
	sieffs_flash_t iFlash;
	sieffs_config_t iConfig;
	TUint32* iKeys;
	TUint32* iVals;
	sieffs_block_t* iBlocks;
	TUint8* iScratch;
	TBool iMounted;
	TFlashCache* iCache;
};

class CSieFfsFileCB : public CFileCB {
public:
	~CSieFfsFileCB();
	void OpenL(CSieFfsMountCB& aMount, const TSieffsPath& aPath, TInt aFlags);
	void RenameL(const TDesC& aNewName);
	void ReadL(TInt aPos, TInt& aLength, const TAny* aDes, const RMessagePtr2& aMessage);
	void WriteL(TInt aPos, TInt& aLength, const TAny* aDes, const RMessagePtr2& aMessage);
	TInt Address(TInt& aPos) const;
	void SetSizeL(TInt aSize);
	void SetEntryL(const TTime& aTime, TUint aSetAttMask, TUint aClearAttMask);
	void FlushDataL();
	void FlushAllL();
	void CheckPos(TInt aPos);
private:
	CSieFfsMountCB& SieFfsMount() const;
private:
	sieffs_file_t iFile;
	TUint iStoredAtt;
	TUint8* iPiece;
	TUint8 iCopy[KCopySize];
};

class CSieFfsDirCB : public CDirCB {
public:
	~CSieFfsDirCB();
	void OpenL(CSieFfsMountCB& aMount, const TDesC& aName);
	void ReadL(TEntry& aEntry);
private:
	sieffs_dir_t iDir;
	TFileName iDirectory;
	TFileName iMatch;
	TEntry iLastEntry;
	TBool iMatchUids;
};

class CSieFfsFormatCB : public CFormatCB {
public:
	void DoFormatStepL();
};

class CSieFfsFileSystem : public CFileSystem {
public:
	TInt Install();
private:
	CMountCB* NewMountL() const;
	CFileCB* NewFileL() const;
	CDirCB* NewDirL() const;
	CFormatCB* NewFormatL() const;
};

CSieFfsMountCB::~CSieFfsMountCB() {
	if (iMounted)
		sieffs_unmount(&iVolume);
	User::Free(iKeys);
	User::Free(iVals);
	User::Free(iBlocks);
	User::Free(iScratch);
	delete iCache;
}

sieffs_volume_t& CSieFfsMountCB::Volume() {
	return iVolume;
}

void CSieFfsMountCB::StampClock() {
	TTime now;
	now.UniversalTime();
	sieffs_set_clock(&iVolume, FatTime(now));
}

int CSieFfsMountCB::FlashRead(sieffs_flash_t* aFlash, uint32_t aOffset, void* aBuffer, uint32_t aLength) {
	CSieFfsMountCB& me = *static_cast<CSieFfsMountCB*>(aFlash->ctx);
	TInt r = me.iCache->Read(*me.LocalDrive(), aOffset, static_cast<TUint8*>(aBuffer), aLength);
	return r == KErrNone ? SIEFFS_OK : SIEFFS_ERR_IO;
}

int CSieFfsMountCB::FlashProgram(sieffs_flash_t* aFlash, uint32_t aOffset, const void* aBuffer, uint32_t aLength) {
	CSieFfsMountCB& me = *static_cast<CSieFfsMountCB*>(aFlash->ctx);
	TPtrC8 data(static_cast<const TUint8*>(aBuffer), aLength);
	me.iCache->Drop(aOffset, aLength);
	return me.LocalDrive()->Write(aOffset, data) == KErrNone ? SIEFFS_OK : SIEFFS_ERR_IO;
}

int CSieFfsMountCB::FlashErase(sieffs_flash_t* aFlash, uint32_t aBlock) {
	CSieFfsMountCB& me = *static_cast<CSieFfsMountCB*>(aFlash->ctx);
	TInt blockSize = aFlash->block_size;
	me.iCache->Drop(aBlock * blockSize, blockSize);
	return me.LocalDrive()->Format(TInt64(aBlock) * blockSize, blockSize) == KErrNone ? SIEFFS_OK : SIEFFS_ERR_IO;
}

void CSieFfsMountCB::SetUpVolumeL() {
	if (iScratch != NULL)
		return;
	User::LeaveIfError(CreateDrive(Drive().DriveNumber()));
	TLocalDriveCapsV2Buf caps;
	User::LeaveIfError(LocalDrive()->Caps(caps));
	TInt blockSize = caps().iEraseBlockSize;
	if (blockSize == 0)
		User::Leave(KErrNotSupported);
	TInt blocks = I64LOW(caps().iSize) / blockSize;

	TInt slots = KMinIndexSlots;
	while (slots < blocks * KIndexSlotsPerBlock)
		slots *= 2;
	iKeys = static_cast<TUint32*>(User::AllocL(slots * sizeof(TUint32)));
	iVals = static_cast<TUint32*>(User::AllocL(slots * sizeof(TUint32)));
	iBlocks = static_cast<sieffs_block_t*>(User::AllocZL(blocks * sizeof(sieffs_block_t)));
	iScratch = static_cast<TUint8*>(User::AllocL(sieffs_scratch_size()));
	iCache = new(ELeave) TFlashCache;

	iFlash.ctx = this;
	iFlash.read = FlashRead;
	iFlash.program = FlashProgram;
	iFlash.erase = FlashErase;
	iFlash.base = 0;
	iFlash.block_size = blockSize;
	iFlash.nblocks = blocks;
	iConfig.layout = SIEFFS_LAYOUT_ELKA;
	iConfig.name = KVolumeName;
	iConfig.chunk_size = KDefaultChunkSize;
	iConfig.index.keys = iKeys;
	iConfig.index.vals = iVals;
	iConfig.index.n = slots;
	iConfig.blocks = iBlocks;
	iConfig.scratch = iScratch;
	iConfig.scratch_size = sieffs_scratch_size();
	iSize = TInt64(blocks) * blockSize;
}

TBool CSieFfsMountCB::HasBlockHeaderL(TUint32 aEnd) {
	TBlockHeader header;
	TPckg<TBlockHeader> data(header);
	User::LeaveIfError(LocalDrive()->Read(aEnd - KBlockHeaderSize, sizeof(header), data));
	TBuf8<sizeof(header.iName)> name(TPtrC8(reinterpret_cast<const TUint8*>(KVolumeName)));
	name.AppendFill(0, name.MaxLength() - name.Length());
	return TPtrC8(header.iName, sizeof(header.iName)) == name &&
		(header.iState == EBlockFormatted || header.iState == EBlockReclaimed);
}

// Whether the drive holds the volume in blocks of its size. A volume of larger blocks has no two headers one block
// apart; one of smaller blocks has as many headers inside the blocks as at their ends
TBool CSieFfsMountCB::HasVolumeL() {
	TInt blocks = iFlash.nblocks;
	TInt inside = 0;
	TBool previous = EFalse;
	TBool adjacent = EFalse;
	for (TInt i = 0; i < blocks; ++i) {
		TUint32 end = (i + 1) * iFlash.block_size;
		for (TUint32 step = end - iFlash.block_size + KHeaderScanStep; step < end; step += KHeaderScanStep) {
			if (HasBlockHeaderL(step))
				++inside;
		}
		TBool present = HasBlockHeaderL(end);
		if (present && previous)
			adjacent = ETrue;
		previous = present;
	}
	return adjacent && inside < blocks / 2;
}

// KErrCorrupt only for a volume whose format did not finish: nothing is lost when it is formatted again
TInt CSieFfsMountCB::MountVolume() {
	TInt r = SymbianError(sieffs_mount(&iVolume, &iFlash, &iConfig));
	iMounted = r == KErrNone;
	if (iMounted) {
		if (!sieffs_formatted(&iVolume))
			return KErrCorrupt;
		r = SymbianError(f32_recover_replace(&iVolume));
	}
	return r == KErrCorrupt ? KErrGeneral : r;
}

// A forced mount, which a format starts with, succeeds whatever the drive holds
void CSieFfsMountCB::MountL(TBool aForceMount) {
	SetUpVolumeL();
	TInt r = HasVolumeL() ? MountVolume() : KErrCorrupt;
	if (!aForceMount)
		User::LeaveIfError(r);
	TPtrC8 volumeName(reinterpret_cast<const TUint8*>(KVolumeName));
	HBufC* name = HBufC::NewL(volumeName.Length());
	name->Des().Copy(volumeName);
	SetVolumeName(name);
}

// sieffs keeps the blocks of other volumes and mounts an erased drive empty, so what is not the volume is erased first
void CSieFfsMountCB::FormatL() {
	SetUpVolumeL();
	if (!iMounted) {
		for (TUint32 block = 0; block < iFlash.nblocks; ++block)
			LeaveIfSieffsError(FlashErase(&iFlash, block));
		iConfig.trust_blank = ETrue;
		LeaveIfSieffsError(sieffs_mount(&iVolume, &iFlash, &iConfig));
		iMounted = ETrue;
	}
	LeaveIfSieffsError(sieffs_format(&iVolume));
}

TInt CSieFfsMountCB::ReMount() {
	return KErrNone;
}

void CSieFfsMountCB::Dismounted() {
}

void CSieFfsMountCB::VolumeL(TVolumeInfo& aVolume) const {
	uint32_t total;
	uint32_t free;
	sieffs_statvfs(&iVolume, &total, &free);
	aVolume.iSize = total;
	aVolume.iFree = free;
}

void CSieFfsMountCB::SetVolumeL(TDes& /*aName*/) {
	User::Leave(KErrNotSupported);
}

void CSieFfsMountCB::MkDirL(const TDesC& aName) {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	StampClock();
	LeaveIfPathError(iVolume, sieffs_mkdir(&iVolume, reinterpret_cast<const char*>(path.Ptr())), path);
}

void CSieFfsMountCB::RmDirL(const TDesC& aName) {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	LeaveIfPathError(iVolume, sieffs_rmdir(&iVolume, reinterpret_cast<const char*>(path.Ptr())), path);
}

void CSieFfsMountCB::DeleteL(const TDesC& aName) {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	sieffs_stat_t st;
	TInt r = sieffs_stat(&iVolume, reinterpret_cast<const char*>(path.Ptr()), &st);
	if (r == SIEFFS_OK && (st.attributes & KEntryAttReadOnly))
		User::Leave(KErrAccessDenied);
	LeaveIfPathError(iVolume, sieffs_unlink(&iVolume, reinterpret_cast<const char*>(path.Ptr())), path);
}

void CSieFfsMountCB::RenameL(const TDesC& aOldName, const TDesC& aNewName) {
	TSieffsPath from;
	TSieffsPath to;
	ToSieffsPath(aOldName, from);
	ToSieffsPath(aNewName, to);
	StampClock();
	TInt r = sieffs_rename(&iVolume, reinterpret_cast<const char*>(from.Ptr()), reinterpret_cast<const char*>(to.Ptr()));
	LeaveIfPathError(iVolume, r, to);
}

void CSieFfsMountCB::ReplaceL(const TDesC& aOldName, const TDesC& aNewName) {
	TSieffsPath from;
	TSieffsPath to;
	ToSieffsPath(aOldName, from);
	ToSieffsPath(aNewName, to);
	const char* source = reinterpret_cast<const char*>(from.Ptr());
	const char* target = reinterpret_cast<const char*>(to.Ptr());
	StampClock();
	TInt r = sieffs_rename(&iVolume, source, target);
	if (r != SIEFFS_ERR_EXIST) {
		LeaveIfPathError(iVolume, r, to);
		return;
	}

	TUint8* piece = static_cast<TUint8*>(User::AllocL(sieffs_piece_size(iVolume.chunk_size)));
	r = f32_replace_existing(&iVolume, source, target, piece);
	User::Free(piece);
	LeaveIfSieffsError(r);
}

void CSieFfsMountCB::EntryL(const TDesC& aName, TEntry& aEntry) const {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	sieffs_stat_t st;
	sieffs_volume_t& volume = const_cast<sieffs_volume_t&>(iVolume);
	LeaveIfPathError(volume, sieffs_stat(&volume, reinterpret_cast<const char*>(path.Ptr()), &st), path);
	TPtr name = aEntry.iName.Des();
	FromUtf8(st.name, name);
	aEntry.iAtt = st.attributes & KEntryAttMaskSupported;
	aEntry.iSize = st.size;
	aEntry.iModified = SymbianTime(st.time);
	ReadUidsL(volume, path, aEntry);
}

void CSieFfsMountCB::SetEntryL(const TDesC& aName, const TTime& aTime, TUint aSetAttMask, TUint aClearAttMask) {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	const char* p = reinterpret_cast<const char*>(path.Ptr());
	if (aSetAttMask & KAttModified)
		LeaveIfPathError(iVolume, sieffs_set_time(&iVolume, p, FatTime(aTime)), path);
	TUint set = aSetAttMask & KChangeableAttributes;
	TUint clear = aClearAttMask & KChangeableAttributes;
	if ((set | clear) == 0)
		return;
	sieffs_stat_t st;
	LeaveIfPathError(iVolume, sieffs_stat(&iVolume, p, &st), path);
	LeaveIfSieffsError(sieffs_set_attr(&iVolume, p, (st.attributes | set) & ~clear));
}

void CSieFfsMountCB::FileOpenL(const TDesC& aName, TUint aMode, TFileOpen aOpen, CFileCB* aFile) {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	TInt flags = (aMode & EFileWrite) ? SIEFFS_O_RDWR : SIEFFS_O_RDONLY;
	if (aOpen == EFileCreate)
		flags = SIEFFS_O_RDWR | SIEFFS_O_CREAT | SIEFFS_O_EXCL;
	else if (aOpen == EFileReplace)
		flags = SIEFFS_O_RDWR | SIEFFS_O_CREAT | SIEFFS_O_TRUNC;
	if (flags & SIEFFS_O_CREAT)
		StampClock();
	static_cast<CSieFfsFileCB*>(aFile)->OpenL(*this, path, flags);
}

void CSieFfsMountCB::DirOpenL(const TDesC& aName, CDirCB* aDir) {
	static_cast<CSieFfsDirCB*>(aDir)->OpenL(*this, aName);
}

void CSieFfsMountCB::RawReadL(TInt64 /*aPos*/, TInt /*aLength*/, const TAny* /*aTrg*/, TInt /*aOffset*/,
		const RMessagePtr2& /*aMessage*/) const {
	User::Leave(KErrNotSupported);
}

void CSieFfsMountCB::RawWriteL(TInt64 /*aPos*/, TInt /*aLength*/, const TAny* /*aSrc*/, TInt /*aOffset*/,
		const RMessagePtr2& /*aMessage*/) {
	User::Leave(KErrNotSupported);
}

void CSieFfsMountCB::GetShortNameL(const TDesC& aLongName, TDes& aShortName) {
	aShortName = TParsePtrC(aLongName).NameAndExt();
}

void CSieFfsMountCB::GetLongNameL(const TDesC& aShortName, TDes& aLongName) {
	aLongName = TParsePtrC(aShortName).NameAndExt();
}

void CSieFfsMountCB::ReadSectionL(const TDesC& aName, TInt aPos, TAny* aTrg, TInt aLength,
		const RMessagePtr2& aMessage) {
	TSieffsPath path;
	ToSieffsPath(aName, path);
	sieffs_file_t file;
	LeaveIfPathError(iVolume, sieffs_open(&iVolume, reinterpret_cast<const char*>(path.Ptr()), SIEFFS_O_RDONLY, NULL,
		&file), path);
	if (aPos >= (TInt) file.size) {
		sieffs_close(&file);
		User::Leave(KErrEof);
	}
	TInt length = Min(aLength, (TInt) file.size - aPos);
	TInt r = sieffs_seek(&file, aPos, SIEFFS_SEEK_SET);
	TBuf8<KCopySize> buffer;
	TInt done = 0;
	while (r >= 0 && done < length) {
		TInt chunk = Min(length - done, KCopySize);
		r = sieffs_read(&file, const_cast<TUint8*>(buffer.Ptr()), chunk);
		if (r <= 0)
			break;
		buffer.SetLength(r);
		if (aMessage.Handle() == KLocalMessageHandle)
			static_cast<TDes8*>(aTrg)->Append(buffer);
		else
			aMessage.WriteL(0, buffer, done);
		done += r;
	}
	sieffs_close(&file);
	LeaveIfSieffsError(r);
}

TFlashCache::TFlashCache() : iUseCount(0) {
	for (TInt i = 0; i < KCachePages; ++i)
		iPages[i].iValid = EFalse;
}

TInt TFlashCache::Read(CProxyDrive& aDrive, TUint32 aOffset, TUint8* aBuffer, TUint32 aLength) {
	while (aLength > 0) {
		TUint32 pageOffset = aOffset - (aOffset % KCachePageSize);
		TInt page = PageFor(aDrive, pageOffset);
		if (page < 0)
			return page;
		TUint32 inPage = aOffset - pageOffset;
		TUint32 chunk = Min<TUint32>(aLength, KCachePageSize - inPage);
		memcpy(aBuffer, iData[page] + inPage, chunk);
		aOffset += chunk;
		aBuffer += chunk;
		aLength -= chunk;
	}
	return KErrNone;
}

TInt TFlashCache::PageFor(CProxyDrive& aDrive, TUint32 aOffset) {
	TInt oldest = 0;
	for (TInt i = 0; i < KCachePages; ++i) {
		if (iPages[i].iValid && iPages[i].iOffset == aOffset) {
			iPages[i].iLastUse = ++iUseCount;
			return i;
		}
		if (!iPages[i].iValid || iPages[i].iLastUse < iPages[oldest].iLastUse)
			oldest = i;
	}
	TPage& page = iPages[oldest];
	TPtr8 data(iData[oldest], KCachePageSize);
	page.iValid = EFalse;
	TInt r = aDrive.Read(aOffset, KCachePageSize, data);
	if (r != KErrNone)
		return r;
	page.iValid = ETrue;
	page.iOffset = aOffset;
	page.iLastUse = ++iUseCount;
	return oldest;
}

void TFlashCache::Drop(TUint32 aOffset, TUint32 aLength) {
	for (TInt i = 0; i < KCachePages; ++i) {
		TPage& page = iPages[i];
		if (page.iValid && page.iOffset < aOffset + aLength && aOffset < page.iOffset + KCachePageSize)
			page.iValid = EFalse;
	}
}

// F32 closes a file by deleting it: what it changed is flushed here, as FAT does
CSieFfsFileCB::~CSieFfsFileCB() {
	if (iFile.open && (Att() & KAttModified))
		TRAP_IGNORE(FlushAllL());
	if (iFile.open)
		sieffs_close(&iFile);
	User::Free(iPiece);
}

CSieFfsMountCB& CSieFfsFileCB::SieFfsMount() const {
	return static_cast<CSieFfsMountCB&>(Mount());
}

void CSieFfsFileCB::OpenL(CSieFfsMountCB& aMount, const TSieffsPath& aPath, TInt aFlags) {
	sieffs_volume_t& volume = aMount.Volume();
	const char* path = reinterpret_cast<const char*>(aPath.Ptr());
	sieffs_stat_t st;
	if (aFlags != SIEFFS_O_RDONLY) {
		TInt r = sieffs_stat(&volume, path, &st);
		if (r != SIEFFS_ERR_NOENT)
			LeaveIfSieffsError(r);
		TBool exists = r == SIEFFS_OK;
		if (exists && (aFlags & SIEFFS_O_EXCL))
			User::Leave(KErrAlreadyExists);
		if (exists && (st.attributes & KEntryAttReadOnly))
			User::Leave(KErrAccessDenied);
		iPiece = static_cast<TUint8*>(User::AllocL(sieffs_piece_size(volume.chunk_size)));
	}
	LeaveIfPathError(volume, sieffs_open(&volume, path, aFlags, iPiece, &iFile), aPath);
	if (aFlags & SIEFFS_O_CREAT)
		FlushDataL();
	LeaveIfSieffsError(sieffs_stat(&volume, path, &st));
	SetSize(iFile.size);
	iStoredAtt = st.attributes & KChangeableAttributes;
	SetAtt(st.attributes);
	SetModified(SymbianTime(st.time));
	if (aFlags & SIEFFS_O_CREAT)
		SetArchiveAttribute();
}

void CSieFfsFileCB::RenameL(const TDesC& aNewName) {
	SieFfsMount().RenameL(FileName(), aNewName);
}

void CSieFfsFileCB::ReadL(TInt aPos, TInt& aLength, const TAny* aDes, const RMessagePtr2& aMessage) {
	if (aPos >= (TInt) iFile.size) {
		aLength = 0;
		return;
	}
	LeaveIfSieffsError(sieffs_seek(&iFile, aPos, SIEFFS_SEEK_SET));
	TInt done = 0;
	while (done < aLength) {
		TInt r = sieffs_read(&iFile, iCopy, Min(aLength - done, KCopySize));
		LeaveIfSieffsError(r);
		if (r == 0)
			break;
		TPtrC8 data(iCopy, r);
		if (aMessage.Handle() == KLocalMessageHandle)
			static_cast<TDes8*>(const_cast<TAny*>(aDes))->Append(data);
		else
			aMessage.WriteL(0, data, done);
		done += r;
	}
	aLength = done;
}

void CSieFfsFileCB::WriteL(TInt aPos, TInt& aLength, const TAny* aDes, const RMessagePtr2& aMessage) {
	SieFfsMount().StampClock();
	LeaveIfSieffsError(sieffs_seek(&iFile, aPos, SIEFFS_SEEK_SET));
	for (TInt done = 0; done < aLength;) {
		TInt chunk = Min(aLength - done, KCopySize);
		TPtr8 data(iCopy, chunk);
		if (aMessage.Handle() == KLocalMessageHandle)
			data.Copy(static_cast<const TDesC8*>(aDes)->Mid(done, chunk));
		else
			aMessage.ReadL(0, data, done);
		LeaveIfSieffsError(sieffs_write(&iFile, iCopy, chunk));
		done += chunk;
	}
	SetSize(iFile.size);
}

TInt CSieFfsFileCB::Address(TInt& /*aPos*/) const {
	return KErrNotSupported;
}

void CSieFfsFileCB::SetSizeL(TInt aSize) {
	SieFfsMount().StampClock();
	LeaveIfSieffsError(sieffs_truncate(&iFile, aSize));
	SetSize(aSize);
}

void CSieFfsFileCB::SetEntryL(const TTime& aTime, TUint aSetAttMask, TUint aClearAttMask) {
	SetAtt((Att() | (aSetAttMask & KChangeableAttributes)) & ~(aClearAttMask & KChangeableAttributes));
	FlushAllL();
	if (aSetAttMask & KAttModified) {
		TSieffsPath path;
		ToSieffsPath(FileName(), path);
		LeaveIfSieffsError(sieffs_set_time(&SieFfsMount().Volume(), reinterpret_cast<const char*>(path.Ptr()),
			FatTime(aTime)));
		SetModified(aTime);
	}
}

void CSieFfsFileCB::FlushDataL() {
	if (iPiece != NULL)
		LeaveIfSieffsError(sieffs_flush(&iFile));
}

// F32 keeps the attributes it changes (archive after a write, for one) in the file until it is flushed
void CSieFfsFileCB::FlushAllL() {
	FlushDataL();
	TUint att = Att() & KChangeableAttributes;
	if (att != iStoredAtt) {
		TSieffsPath path;
		ToSieffsPath(FileName(), path);
		LeaveIfSieffsError(sieffs_set_attr(&SieFfsMount().Volume(), reinterpret_cast<const char*>(path.Ptr()), att));
		iStoredAtt = att;
	}
	SetAtt(Att() & ~KAttModified);
}

void CSieFfsFileCB::CheckPos(TInt /*aPos*/) {
}

CSieFfsDirCB::~CSieFfsDirCB() {
	if (iDir.open)
		sieffs_closedir(&iDir);
}

// F32 opens "\DIR\PATTERN": the directory is read, the pattern picks the entries; "\DIR\" reads them all
void CSieFfsDirCB::OpenL(CSieFfsMountCB& aMount, const TDesC& aName) {
	TParsePtrC parse(aName);
	iDirectory = parse.Path();
	iMatch = parse.NameAndExt();
	if (iMatch.Length() == 0)
		iMatch.Append(KMatchAny);
	iMatchUids = iUidType != TUidType();
	TSieffsPath path;
	ToSieffsPath(iDirectory, path);
	TInt r = sieffs_opendir(&aMount.Volume(), reinterpret_cast<const char*>(path.Ptr()), &iDir);
	User::LeaveIfError(r == SIEFFS_ERR_NOENT ? KErrPathNotFound : SymbianError(r));
}

// F32 sets iPending when the entry read last did not fit the client's buffer: it is read again
void CSieFfsDirCB::ReadL(TEntry& aEntry) {
	if (iPending) {
		iPending = EFalse;
		aEntry = iLastEntry;
		return;
	}
	CSieFfsMountCB& mount = static_cast<CSieFfsMountCB&>(Mount());
	sieffs_dirent_t entry;
	for (;;) {
		TInt r = sieffs_readdir(&iDir, &entry);
		LeaveIfSieffsError(r);
		if (r == 0)
			User::Leave(KErrEof);
		if (iDirectory.Length() == 1) {
			TPtrC8 leaf(reinterpret_cast<const TUint8*>(entry.name));
			if (leaf == _L8(REPLACE_LOG).Mid(1) || leaf == _L8(REPLACE_BACKUP).Mid(1))
				continue;
		}
		TPtr name = aEntry.iName.Des();
		FromUtf8(entry.name, name);
		TUint attributes = entry.attributes & KEntryAttMaskSupported;
		if (!NameMatches(aEntry.iName, iMatch))
			continue;
		if (!mount.MatchEntryAtt(attributes, iAtt))
			continue;
		aEntry.iAtt = attributes;
		aEntry.iSize = entry.size;
		TFileName fullName(iDirectory);
		if (aEntry.iName.Length() > fullName.MaxLength() - fullName.Length())
			User::Leave(KErrBadName);
		fullName.Append(aEntry.iName);
		TSieffsPath path;
		ToSieffsPath(fullName, path);
		aEntry.iType = TUidType();
		if (iMatchUids || (iAtt & KEntryAttAllowUid))
			ReadUidsL(mount.Volume(), path, aEntry);
		if (iMatchUids && !UidsMatch(iUidType, aEntry.iType))
			continue;
		sieffs_stat_t st;
		LeaveIfSieffsError(sieffs_stat(&mount.Volume(), reinterpret_cast<const char*>(path.Ptr()), &st));
		aEntry.iModified = SymbianTime(st.time);
		iLastEntry = aEntry;
		return;
	}
}

void CSieFfsFormatCB::DoFormatStepL() {
	static_cast<CSieFfsMountCB&>(Mount()).FormatL();
	iCurrentStep = 0;
}

TInt CSieFfsFileSystem::Install() {
	iVersion = TVersion(KF32MajorVersionNumber, KF32MinorVersionNumber, KF32BuildVersionNumber);
	return SetName(&KSieFfsName);
}

CMountCB* CSieFfsFileSystem::NewMountL() const {
	return new(ELeave) CSieFfsMountCB;
}

CFileCB* CSieFfsFileSystem::NewFileL() const {
	return new(ELeave) CSieFfsFileCB;
}

CDirCB* CSieFfsFileSystem::NewDirL() const {
	return new(ELeave) CSieFfsDirCB;
}

CFormatCB* CSieFfsFileSystem::NewFormatL() const {
	return new(ELeave) CSieFfsFormatCB;
}

extern "C" EXPORT_C CFileSystem* CreateFileSystem() {
	return new CSieFfsFileSystem;
}
