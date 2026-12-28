#include <locmedia.h>
#include <platform.h>
#include <variantmediadef.h>
#include <pmb8876_nor.h>

_LIT(KNorPddName, "Media.Nor");
_LIT(KNorDriveName, NOR_DRIVENAME);
static const TInt KNorDriveNumbers[NOR_DRIVECOUNT] = {NOR_DRIVELIST};
const TInt KNorCopySize = 1024;

class DPhysicalDeviceMediaNor : public DPhysicalDevice {
public:
	DPhysicalDeviceMediaNor();
	virtual TInt Install();
	virtual void GetCaps(TDes8& aDes) const;
	virtual TInt Create(DBase*& aChannel, TInt aMediaId, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Validate(TInt aDeviceType, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Info(TInt aFunction, TAny* a1);
};

// The flash as it is, for a flash file system: a write programs (it can only clear bits), a format erases whole blocks.
// The areas of all chips follow each other in one drive. Its block is the largest of the chips' blocks
class DMediaDriverNor : public DMediaDriver {
public:
	DMediaDriverNor(TInt aMediaId);
	void DoCreate();
	virtual TInt Request(TLocDrvRequest& aRequest);
	virtual void Disconnect(DLocalDrive* aLocalDrive, TThreadMessage* aMsg);
	virtual TInt PartitionInfo(TPartitionInfo& aInfo);
	virtual void NotifyPowerDown();
	virtual void NotifyEmergencyPowerDown();
private:
	TInt OpenAreas();
	TInt Caps(TLocDrvRequest& aRequest);
	TInt Read(TLocDrvRequest& aRequest);
	TInt Write(TLocDrvRequest& aRequest);
	TInt Format(TLocDrvRequest& aRequest);
	TBool IsInDrive(TLocDrvRequest& aRequest) const;
	TPhysAddr FindAddress(TInt aPos, TInt& aLength) const;
private:
	TNorArea iAreas[KMaxFlashChips];
	TInt iSize;
	TInt iBlockSize;
	TUint8 iCopy[KNorCopySize];
};

DPhysicalDeviceMediaNor::DPhysicalDeviceMediaNor() {
	iUnitsMask = 0x1;
	iVersion = TVersion(KMediaDriverInterfaceMajorVersion, KMediaDriverInterfaceMinorVersion,
		KMediaDriverInterfaceBuildVersion);
}

TInt DPhysicalDeviceMediaNor::Install() {
	return SetName(&KNorPddName);
}

void DPhysicalDeviceMediaNor::GetCaps(TDes8& /*aDes*/) const {
}

TInt DPhysicalDeviceMediaNor::Create(DBase*& aChannel, TInt aMediaId, const TDesC8* /*aInfo*/, const TVersion& aVer) {
	if (!Kern::QueryVersionSupported(iVersion, aVer))
		return KErrNotSupported;
	DMediaDriverNor* driver = new DMediaDriverNor(aMediaId);
	aChannel = driver;
	if (driver == NULL)
		return KErrNoMemory;
	driver->DoCreate();
	return KErrNone;
}

TInt DPhysicalDeviceMediaNor::Validate(TInt aDeviceType, const TDesC8* /*aInfo*/, const TVersion& aVer) {
	if (!Kern::QueryVersionSupported(iVersion, aVer))
		return KErrNotSupported;
	return aDeviceType == MEDIA_DEVICE_NOR ? KErrNone : KErrNotSupported;
}

TInt DPhysicalDeviceMediaNor::Info(TInt aFunction, TAny* /*a1*/) {
	return aFunction == EPriority ? KMediaDriverPriorityNormal : KErrNotSupported;
}

DMediaDriverNor::DMediaDriverNor(TInt aMediaId)
	: DMediaDriver(aMediaId) {
}

// ESTART panics when a fixed drive does not open, so a drive without flash to use is there but empty
void DMediaDriverNor::DoCreate() {
	TInt r = OpenAreas();
	if (r != KErrNone)
		Kern::Printf("NOR: the drive is empty: %d", r);
	SetTotalSizeInBytes(iSize);
}

TInt DMediaDriverNor::OpenAreas() {
	TNorArea areas[KMaxFlashChips];
	TInt count;
	TInt r = NorBoardAreas(areas, count);
	if (r != KErrNone)
		return r;
	for (TInt i = 0; i < count; ++i) {
		TInt chipBlockSize;
		r = Pmb8876Nor::LargestBlock(areas[i].iBase, chipBlockSize);
		if (r != KErrNone)
			return r;
		iBlockSize = Max(iBlockSize, chipBlockSize);
	}

	TUint32 blockMask = iBlockSize - 1;
	TNorArea* next = iAreas;
	for (TInt i = 0; i < count; ++i) {
		TUint32 start = (areas[i].iBase + blockMask) & ~blockMask;
		TUint32 end = (areas[i].iBase + areas[i].iSize) & ~blockMask;
		if (start >= end)
			continue;
		TNorArea& area = *next++;
		area.iBase = start;
		area.iSize = end - start;
		iSize += area.iSize;
		Kern::Printf("NOR: %d blocks of %d KB at %08X", area.iSize / iBlockSize, iBlockSize >> 10, area.iBase);
	}
	return iSize > 0 ? KErrNone : KErrNotSupported;
}

TInt DMediaDriverNor::Request(TLocDrvRequest& aRequest) {
	switch (aRequest.Id()) {
		case DLocalDrive::ECaps:
			return Caps(aRequest);
		case DLocalDrive::ERead:
			return Read(aRequest);
		case DLocalDrive::EWrite:
			return Write(aRequest);
		case DLocalDrive::EFormat:
			return Format(aRequest);
		default:
			return KErrNotSupported;
	}
}

void DMediaDriverNor::Disconnect(DLocalDrive* /*aLocalDrive*/, TThreadMessage* /*aMsg*/) {
}

TInt DMediaDriverNor::PartitionInfo(TPartitionInfo& aInfo) {
	aInfo.iPartitionCount = 1;
	aInfo.iEntry[0].iPartitionBaseAddr = 0;
	aInfo.iEntry[0].iPartitionLen = aInfo.iMediaSizeInBytes = TotalSizeInBytes();
	aInfo.iEntry[0].iPartitionType = KPartitionTypeEneaLFFS;
	return KErrNone;
}

void DMediaDriverNor::NotifyPowerDown() {
}

void DMediaDriverNor::NotifyEmergencyPowerDown() {
}

TInt DMediaDriverNor::Caps(TLocDrvRequest& aRequest) {
	TLocalDriveCapsV6& caps = *reinterpret_cast<TLocalDriveCapsV6*>(aRequest.RemoteDes());
	caps.iType = EMediaFlash;
	caps.iConnectionBusType = EConnectionBusInternal;
	caps.iDriveAtt = KDriveAttLocal | KDriveAttInternal;
	caps.iMediaAtt = KMediaAttFormattable;
	caps.iFileSystemId = KDriveFileSysLFFS;
	caps.iPartitionType = KPartitionTypeEneaLFFS;
	caps.iSize = aRequest.Drive()->iPartitionLen;
	caps.iEraseBlockSize = iBlockSize;
	caps.iBlockSize = sizeof(TUint16);
	SetTotalSizeInBytes(caps);
	return KErrNone;
}

TBool DMediaDriverNor::IsInDrive(TLocDrvRequest& aRequest) const {
	if (iSize == 0)
		return EFalse;
	return aRequest.Pos() >= 0 && aRequest.Length() >= 0 && aRequest.Pos() + aRequest.Length() <= iSize;
}

// The address of a position in the drive. Shortens the length to what follows it in the same area
TPhysAddr DMediaDriverNor::FindAddress(TInt aPos, TInt& aLength) const {
	const TNorArea* area = iAreas;
	while (aPos >= area->iSize) {
		aPos -= area->iSize;
		++area;
	}
	aLength = Min(aLength, area->iSize - aPos);
	return area->iBase + aPos;
}

TInt DMediaDriverNor::Read(TLocDrvRequest& aRequest) {
	if (!IsInDrive(aRequest))
		return KErrArgument;
	TInt pos = I64LOW(aRequest.Pos());
	TInt length = I64LOW(aRequest.Length());
	for (TInt done = 0; done < length;) {
		TInt chunk = length - done;
		TPhysAddr address = FindAddress(pos + done, chunk);
		const TUint8* flash;
		TInt r = Pmb8876Nor::ReadStart(address, chunk, flash);
		if (r != KErrNone)
			return r;
		TPtrC8 data(flash, chunk);
		r = aRequest.WriteRemote(&data, done);
		Pmb8876Nor::ReadStop(address, chunk);
		if (r != KErrNone)
			return r;
		done += chunk;
	}
	return KErrNone;
}

TInt DMediaDriverNor::Write(TLocDrvRequest& aRequest) {
	if (!IsInDrive(aRequest) || ((aRequest.Pos() | aRequest.Length()) & (sizeof(TUint16) - 1)))
		return KErrArgument;
	TInt pos = I64LOW(aRequest.Pos());
	TInt length = I64LOW(aRequest.Length());
	for (TInt done = 0; done < length;) {
		TInt chunk = Min(length - done, KNorCopySize - (pos + done) % KNorCopySize);
		TPhysAddr address = FindAddress(pos + done, chunk);
		TPtr8 data(iCopy, chunk);
		TInt r = aRequest.ReadRemote(&data, done);
		if (r == KErrNone)
			r = Pmb8876Nor::Program(address, iCopy, chunk);
		if (r != KErrNone)
			return r;
		done += chunk;
	}
	return KErrNone;
}

TInt DMediaDriverNor::Format(TLocDrvRequest& aRequest) {
	if (!IsInDrive(aRequest) || aRequest.Length() == 0 || (I64LOW(aRequest.Pos()) % iBlockSize) != 0)
		return KErrArgument;
	TInt length = iBlockSize;
	TPhysAddr address = FindAddress(I64LOW(aRequest.Pos()), length);
	TInt r = Pmb8876Nor::Erase(address, length);
	if (r != KErrNone)
		return r;
	aRequest.Length() = iBlockSize;
	return KErrNone;
}

DECLARE_EXTENSION_PDD() {
	return new DPhysicalDeviceMediaNor;
}

DECLARE_STANDARD_EXTENSION() {
	DPrimaryMediaBase* media = new DPrimaryMediaBase;
	if (media == NULL)
		return KErrNoMemory;
	return LocDrv::RegisterMediaDevice(MEDIA_DEVICE_NOR, NOR_DRIVECOUNT, &KNorDriveNumbers[0], media, NOR_NUMMEDIA,
		KNorDriveName);
}
