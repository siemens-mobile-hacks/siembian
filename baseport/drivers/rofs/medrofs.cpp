#include <locmedia.h>
#include <platform.h>
#include <variantmediadef.h>

_LIT(KRofsPddName, "Media.Rofs");
_LIT(KRofsDriveName, "Rofs");
_LIT(KRofsCacheLock, "RofsCache");
const TInt KRofsDrive = ROFS_DRIVELIST;
const TInt KBlockSize = 16 * 1024;
const TInt KBlockAlignment = 4;
const TUint32 KLz4Magic = 0x344C4652;

struct TRofsFooter {
	TUint32 iMagic;
	TUint32 iSize;
};

class DPhysicalDeviceRofs : public DPhysicalDevice {
public:
	DPhysicalDeviceRofs();
	virtual TInt Install();
	virtual void GetCaps(TDes8& /*aDes*/) const;
	virtual TInt Create(DBase*& aChannel, TInt aMediaId, const TDesC8* /*aInfo*/, const TVersion& aVer);
	virtual TInt Validate(TInt aDeviceType, const TDesC8* /*aInfo*/, const TVersion& aVer);
	virtual TInt Info(TInt aFunction, TAny* /*a1*/);
};

class DMediaDriverRofs : public DMediaDriver {
public:
	DMediaDriverRofs(TInt aMediaId);
	virtual ~DMediaDriverRofs();
	TInt DoCreate();
	virtual TInt Request(TLocDrvRequest& aRequest);
	virtual void Disconnect(DLocalDrive* /*aLocalDrive*/, TThreadMessage* /*aMsg*/);
	virtual TInt PartitionInfo(TPartitionInfo& aInfo);
	virtual void NotifyPowerDown();
	virtual void NotifyEmergencyPowerDown();
private:
	TInt Read(TLocDrvRequest& aRequest);
	TInt Map(TLocalDriveMapping& aMapping) const;
	TBool IsPacked(TInt aBlock) const;
	TInt BlockLength(TInt aBlock) const;
	TInt LoadBlock(TInt aBlock);
private:
	const TUint32* iOffsets;
	const TUint8* iData;
	TInt iSize;
	DMutex* iLock;
	TInt iCachedBlock;
	TUint8 iCache[KBlockSize];
};

static TInt ReadLength(const TUint8*& aSrc, const TUint8* aEnd, TInt aLength) {
	if (aLength != 15)
		return aLength;
	TInt extra;
	do {
		if (aSrc == aEnd)
			return KErrCorrupt;
		extra = *aSrc++;
		aLength += extra;
		if (aLength > KBlockSize)
			return KErrCorrupt;
	} while (extra == 255);
	return aLength;
}

static TInt DecodeBlock(const TUint8* aSrc, TInt aSize, TUint8* aDst, TInt aLength) {
	const TUint8* end = aSrc + aSize;
	TInt written = 0;
	while (aSrc < end) {
		TUint8 token = *aSrc++;
		TInt literals = ReadLength(aSrc, end, token >> 4);
		if (literals < 0 || literals > end - aSrc || literals > aLength - written)
			return KErrCorrupt;
		memcpy(aDst + written, aSrc, literals);
		written += literals;
		aSrc += literals;
		if (written == aLength)
			return end - aSrc < KBlockAlignment ? KErrNone : KErrCorrupt;

		if (end - aSrc < 2)
			return KErrCorrupt;
		TInt offset = aSrc[0] | (aSrc[1] << 8);
		aSrc += 2;
		if (!offset || offset > written)
			return KErrCorrupt;
		TInt match = ReadLength(aSrc, end, token & 15);
		if (match < 0 || match + 4 > aLength - written)
			return KErrCorrupt;
		match += 4;
		while (match) {
			TInt chunk = Min(offset, match);
			memcpy(aDst + written, aDst + written - offset, chunk);
			written += chunk;
			match -= chunk;
			offset += chunk;
		}
	}
	return KErrCorrupt;
}

DPhysicalDeviceRofs::DPhysicalDeviceRofs() {
	iUnitsMask = 1;
	iVersion = TVersion(KMediaDriverInterfaceMajorVersion, KMediaDriverInterfaceMinorVersion,
		KMediaDriverInterfaceBuildVersion);
}

TInt DPhysicalDeviceRofs::Install() {
	return SetName(&KRofsPddName);
}

void DPhysicalDeviceRofs::GetCaps(TDes8& /*aDes*/) const {
}

TInt DPhysicalDeviceRofs::Create(DBase*& aChannel, TInt aMediaId, const TDesC8* /*aInfo*/, const TVersion& aVer) {
	if (!Kern::QueryVersionSupported(iVersion, aVer))
		return KErrNotSupported;
	DMediaDriverRofs* driver = new DMediaDriverRofs(aMediaId);
	if (!driver)
		return KErrNoMemory;
	aChannel = driver;
	return driver->DoCreate();
}

TInt DPhysicalDeviceRofs::Validate(TInt aDeviceType, const TDesC8* /*aInfo*/, const TVersion& aVer) {
	if (aDeviceType != MEDIA_DEVICE_ROFS || !Kern::QueryVersionSupported(iVersion, aVer))
		return KErrNotSupported;
	return KErrNone;
}

TInt DPhysicalDeviceRofs::Info(TInt aFunction, TAny* /*a1*/) {
	return aFunction == EPriority ? KMediaDriverPriorityNormal : KErrNotSupported;
}

DMediaDriverRofs::DMediaDriverRofs(TInt aMediaId)
	: DMediaDriver(aMediaId), iCachedBlock(-1) {
}

DMediaDriverRofs::~DMediaDriverRofs() {
	if (iLock)
		iLock->Close(NULL);
}

TInt DMediaDriverRofs::DoCreate() {
	const TRomHeader& rom = Epoc::RomHeader();
	const TRofsFooter* footer = reinterpret_cast<const TRofsFooter*>(rom.iRomBase + rom.iRomSize) - 1;
	if (footer->iMagic != KLz4Magic || !footer->iSize || footer->iSize > KMaxTInt)
		return KErrCorrupt;
	iSize = footer->iSize;
	TInt blocks = (iSize - 1) / KBlockSize + 1;
	TUint32 indexSize = (blocks + 1) * sizeof(TUint32) + sizeof(TRofsFooter);
	if (indexSize >= rom.iRomSize)
		return KErrCorrupt;
	iOffsets = reinterpret_cast<const TUint32*>(footer) - (blocks + 1);
	if (iOffsets[0] != 0 || iOffsets[blocks] > rom.iRomSize - indexSize)
		return KErrCorrupt;
	for (TInt i = 0; i < blocks; ++i) {
		if (iOffsets[i + 1] <= iOffsets[i] || iOffsets[i + 1] - iOffsets[i] > (TUint32) BlockLength(i) ||
				iOffsets[i + 1] % KBlockAlignment)
			return KErrCorrupt;
	}
	iData = reinterpret_cast<const TUint8*>(iOffsets) - iOffsets[blocks];
	SetTotalSizeInBytes(iSize);
	return Kern::MutexCreate(iLock, KRofsCacheLock, KMutexOrdGeneral1);
}

TInt DMediaDriverRofs::BlockLength(TInt aBlock) const {
	return Min(KBlockSize, iSize - aBlock * KBlockSize);
}

TBool DMediaDriverRofs::IsPacked(TInt aBlock) const {
	return iOffsets[aBlock + 1] - iOffsets[aBlock] != (TUint32) BlockLength(aBlock);
}

TInt DMediaDriverRofs::LoadBlock(TInt aBlock) {
	if (iCachedBlock == aBlock)
		return KErrNone;
	iCachedBlock = -1;
	TInt length = BlockLength(aBlock);
	const TUint8* src = iData + iOffsets[aBlock];
	if (IsPacked(aBlock)) {
		TInt r = DecodeBlock(src, iOffsets[aBlock + 1] - iOffsets[aBlock], iCache, length);
		if (r != KErrNone)
			return r;
	} else {
		memcpy(iCache, src, length);
	}
	iCachedBlock = aBlock;
	return KErrNone;
}

TInt DMediaDriverRofs::Read(TLocDrvRequest& aRequest) {
	if (aRequest.Pos() < 0 || aRequest.Pos() > iSize)
		return KErrArgument;
	TInt pos = I64LOW(aRequest.Pos());
	if (aRequest.Length() < 0 || aRequest.Length() > iSize - pos)
		return KErrArgument;
	TInt length = I64LOW(aRequest.Length());
	for (TInt done = 0; done < length;) {
		TInt r = LoadBlock(pos / KBlockSize);
		if (r != KErrNone)
			return r;
		TInt offset = pos % KBlockSize;
		TInt chunk = Min(length - done, KBlockSize - offset);
		TPtrC8 data(iCache + offset, chunk);
		r = aRequest.WriteRemote(&data, done);
		if (r != KErrNone)
			return r;
		pos += chunk;
		done += chunk;
	}
	return KErrNone;
}

// Blocks that are not packed follow each other in the ROM as they do on the media
TInt DMediaDriverRofs::Map(TLocalDriveMapping& aMapping) const {
	TUint size = iSize;
	if (!aMapping.iLength || aMapping.iPos >= size || aMapping.iLength > size - aMapping.iPos)
		return KErrArgument;
	TInt first = aMapping.iPos / KBlockSize;
	TInt last = (aMapping.iPos + aMapping.iLength - 1) / KBlockSize;
	for (TInt i = first; i <= last; ++i) {
		if (IsPacked(i))
			return KErrNotSupported;
	}
	aMapping.iAddress = iData + iOffsets[first] + aMapping.iPos % KBlockSize;
	return KErrNone;
}

TInt DMediaDriverRofs::Request(TLocDrvRequest& aRequest) {
	switch (aRequest.Id()) {
		case DLocalDrive::ECaps: {
			TLocalDriveCapsV6& caps = *reinterpret_cast<TLocalDriveCapsV6*>(aRequest.RemoteDes());
			caps.iType = EMediaFlash;
			caps.iConnectionBusType = EConnectionBusInternal;
			caps.iDriveAtt = KDriveAttLocal | KDriveAttInternal;
			caps.iMediaAtt = KMediaAttWriteProtected;
			caps.iFileSystemId = KDriveFileSysROFS;
			caps.iPartitionType = KPartitionTypeRofs;
			caps.iSize = iSize;
			caps.iBlockSize = KBlockSize;
			SetTotalSizeInBytes(caps);
			return KErrNone;
		}
		case DLocalDrive::ERead: {
			NKern::ThreadEnterCS();
			Kern::MutexWait(*iLock);
			TInt r = Read(aRequest);
			Kern::MutexSignal(*iLock);
			NKern::ThreadLeaveCS();
			return r;
		}
		case DLocalDrive::EControlIO: {
			if (aRequest.Int0() != KLocalDriveControlMap)
				return KErrNotSupported;
			TLocalDriveMapping mapping;
			kumemget32(&mapping, aRequest.Ptr1(), sizeof(mapping));
			TInt r = Map(mapping);
			if (r == KErrNone)
				kumemput32(aRequest.Ptr1(), &mapping, sizeof(mapping));
			return r;
		}
		case DLocalDrive::EWrite:
		case DLocalDrive::EFormat:
			return KErrAccessDenied;
		default:
			return KErrNotSupported;
	}
}

TInt DMediaDriverRofs::PartitionInfo(TPartitionInfo& aInfo) {
	aInfo.iPartitionCount = 1;
	aInfo.iEntry[0].iPartitionBaseAddr = 0;
	aInfo.iEntry[0].iPartitionLen = aInfo.iMediaSizeInBytes = iSize;
	aInfo.iEntry[0].iPartitionType = KPartitionTypeRofs;
	return KErrNone;
}

void DMediaDriverRofs::Disconnect(DLocalDrive* /*aLocalDrive*/, TThreadMessage* /*aMsg*/) {
}

void DMediaDriverRofs::NotifyPowerDown() {
}

void DMediaDriverRofs::NotifyEmergencyPowerDown() {
}

DECLARE_EXTENSION_PDD() {
	return new DPhysicalDeviceRofs;
}

DECLARE_STANDARD_EXTENSION() {
	DPrimaryMediaBase* media = new DPrimaryMediaBase;
	if (!media)
		return KErrNoMemory;
	return LocDrv::RegisterMediaDevice(MEDIA_DEVICE_ROFS, 1, &KRofsDrive, media, 1, KRofsDriveName);
}
