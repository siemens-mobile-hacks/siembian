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

// The flash as it is, for a flash file system: a write programs (it can only clear bits), a format erases whole blocks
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
	TInt OpenArea();
	TInt Caps(TLocDrvRequest& aRequest);
	TInt Read(TLocDrvRequest& aRequest);
	TInt Write(TLocDrvRequest& aRequest);
	TInt Format(TLocDrvRequest& aRequest);
	TBool IsInArea(TLocDrvRequest& aRequest) const;
private:
	TNorArea iArea;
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
	TInt r = OpenArea();
	if (r != KErrNone)
		Kern::Printf("NOR: the drive is empty: %d", r);
	SetTotalSizeInBytes(iArea.iSize);
}

TInt DMediaDriverNor::OpenArea() {
	TNorArea area;
	TInt r = NorBoardArea(area);
	if (r != KErrNone)
		return r;
	r = Pmb8876Nor::LargestBlock(area.iBase, iBlockSize);
	if (r != KErrNone)
		return r;

	TUint32 blockMask = iBlockSize - 1;
	TUint32 start = (area.iBase + blockMask) & ~blockMask;
	TUint32 end = (area.iBase + area.iSize) & ~blockMask;
	if (start >= end)
		return KErrNotSupported;
	area.iBase = start;
	area.iSize = end - start;
	iArea = area;
	Kern::Printf("NOR: %d blocks of %d KB at %08X", iArea.iSize / iBlockSize, iBlockSize >> 10, iArea.iBase);
	return KErrNone;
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

TBool DMediaDriverNor::IsInArea(TLocDrvRequest& aRequest) const {
	if (iArea.iSize == 0)
		return EFalse;
	return aRequest.Pos() >= 0 && aRequest.Length() >= 0 && aRequest.Pos() + aRequest.Length() <= iArea.iSize;
}

TInt DMediaDriverNor::Read(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest))
		return KErrArgument;
	TPhysAddr address = iArea.iBase + I64LOW(aRequest.Pos());
	TInt length = I64LOW(aRequest.Length());
	const TUint8* flash;
	TInt r = Pmb8876Nor::ReadStart(address, length, flash);
	if (r != KErrNone)
		return r;
	TPtrC8 data(flash, length);
	r = aRequest.WriteRemote(&data, 0);
	Pmb8876Nor::ReadStop(address, length);
	return r;
}

TInt DMediaDriverNor::Write(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest) || ((aRequest.Pos() | aRequest.Length()) & (sizeof(TUint16) - 1)))
		return KErrArgument;
	TPhysAddr address = iArea.iBase + I64LOW(aRequest.Pos());
	TInt length = I64LOW(aRequest.Length());
	for (TInt done = 0; done < length;) {
		TInt chunk = Min(length - done, KNorCopySize - TInt((address + done) % KNorCopySize));
		TPtr8 data(iCopy, chunk);
		TInt r = aRequest.ReadRemote(&data, done);
		if (r == KErrNone)
			r = Pmb8876Nor::Program(address + done, iCopy, chunk);
		if (r != KErrNone)
			return r;
		done += chunk;
	}
	return KErrNone;
}

TInt DMediaDriverNor::Format(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest) || (I64LOW(aRequest.Pos()) % iBlockSize) != 0)
		return KErrArgument;
	TInt r = Pmb8876Nor::Erase(iArea.iBase + I64LOW(aRequest.Pos()), iBlockSize);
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
