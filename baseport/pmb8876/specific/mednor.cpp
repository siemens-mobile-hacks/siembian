#include <locmedia.h>
#include <platform.h>
#include <variantmediadef.h>
#include <pmb8876.h>
#include <pmb8876_nor.h>
#include "norflash.h"

_LIT(KNorPddName, "Media.Nor");
_LIT(KNorDriveName, NOR_DRIVENAME);
static const TInt KNorDriveNumbers[NOR_DRIVECOUNT] = {NOR_DRIVELIST};
const TInt KNorCopySize = 1024;
// CFI query words (JESD68): "QRY", the primary command set and the write buffer size as a power of 2
const TInt KCfiWords = 0x2C;
const TInt KCfiQry = 0x10;
const TInt KCfiCommandSet = 0x13;
const TInt KCfiWriteBufferSize = 0x2A;
const TUint16 KCfiIntelExtended = 0x0001;
const TUint16 KCfiIntelStandard = 0x0003;
const TUint16 KCfiIntelPerformance = 0x0200;
const TUint16 KNorStatusLocked = 0x02;

typedef TUint16 (*TNorFlashRun)(TNorCommand* aCommand);

class DPhysicalDeviceMediaNor : public DPhysicalDevice {
public:
	DPhysicalDeviceMediaNor();
	virtual TInt Install();
	virtual void GetCaps(TDes8& aDes) const;
	virtual TInt Create(DBase*& aChannel, TInt aMediaId, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Validate(TInt aDeviceType, const TDesC8* aInfo, const TVersion& aVer);
	virtual TInt Info(TInt aFunction, TAny* a1);
};

// The flash as it is, for a flash file system: a write programs (it can only clear bits), a format erases whole
// blocks. As the EL71 firmware, the commands run from RAM with interrupts masked and suspend while interrupts run,
// so the drive may share a flash bank with the ROM; Intel and ST command sets (CFI 0x0001, 0x0003, 0x0200).
class DMediaDriverNor : public DMediaDriver {
public:
	DMediaDriverNor(TInt aMediaId);
	TInt DoCreate();
	virtual TInt Request(TLocDrvRequest& aRequest);
	virtual void Disconnect(DLocalDrive* aLocalDrive, TThreadMessage* aMsg);
	virtual TInt PartitionInfo(TPartitionInfo& aInfo);
	virtual void NotifyPowerDown();
	virtual void NotifyEmergencyPowerDown();
private:
	TInt Caps(TLocDrvRequest& aRequest);
	TInt Read(TLocDrvRequest& aRequest);
	TInt Write(TLocDrvRequest& aRequest);
	TInt Format(TLocDrvRequest& aRequest);
	TBool IsInArea(TLocDrvRequest& aRequest) const;
	TUint16 Run(TUint32 aOffset, TUint16 aSetup, TUint16 aConfirm, TUint16* aData, TInt aWords);
	TInt Unlock(TUint32 aOffset);
	TInt Program(TUint32 aOffset, TUint16* aWords, TInt aLength);
private:
	TNorArea iArea;
	DPlatChunkHw* iChunk;
	TLinAddr iBase;
	TNorFlashRun iFlashRun;
	TInt iWriteBufferSize;
	TUint16 iCopy[KNorCopySize / sizeof(TUint16)];
};

static TInt NorError(TUint16 aStatus) {
	if (aStatus & KNorStatusLocked)
		return KErrAccessDenied;
	return (aStatus & KNorStatusErrors) ? KErrGeneral : KErrNone;
}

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
	return driver->DoCreate();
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

TInt DMediaDriverNor::DoCreate() {
	TInt r = NorBoardArea(iArea);
	if (r != KErrNone)
		return r;
	r = DPlatChunkHw::New(iChunk, iArea.iBase, iArea.iSize, EMapAttrSupRw | EMapAttrFullyBlocking);
	if (r != KErrNone)
		return r;
	iBase = iChunk->LinearAddress();

	TInt runSize = NorFlashRunEnd - reinterpret_cast<const TUint8*>(&NorFlashRun);
	TAny* run = Kern::Alloc(runSize);
	if (run == NULL)
		return KErrNoMemory;
	memcpy(run, reinterpret_cast<const TAny*>(&NorFlashRun), runSize);
	Cache::IMB_Range(reinterpret_cast<TLinAddr>(run), runSize);
	iFlashRun = reinterpret_cast<TNorFlashRun>(run);

	TUint16 cfi[KCfiWords];
	Run(0, ENorQueryCfi, 0, cfi, KCfiWords);
	TUint16 commandSet = cfi[KCfiCommandSet] | (cfi[KCfiCommandSet + 1] << 8);
	TBool qry = cfi[KCfiQry] == 'Q' && cfi[KCfiQry + 1] == 'R' && cfi[KCfiQry + 2] == 'Y';
	TBool intel = commandSet == KCfiIntelExtended || commandSet == KCfiIntelStandard ||
		commandSet == KCfiIntelPerformance;
	if (!qry || !intel)
		return KErrNotSupported;
	iWriteBufferSize = Min(1 << cfi[KCfiWriteBufferSize], KNorCopySize);
	SetTotalSizeInBytes(iArea.iSize);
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
	caps.iEraseBlockSize = iArea.iBlockSize;
	caps.iBlockSize = sizeof(TUint16);
	SetTotalSizeInBytes(caps);
	return KErrNone;
}

TBool DMediaDriverNor::IsInArea(TLocDrvRequest& aRequest) const {
	return aRequest.Pos() >= 0 && aRequest.Length() >= 0 && aRequest.Pos() + aRequest.Length() <= iArea.iSize;
}

TUint16 DMediaDriverNor::Run(TUint32 aOffset, TUint16 aSetup, TUint16 aConfirm, TUint16* aData, TInt aWords) {
	TNorCommand command;
	command.iAddress = reinterpret_cast<volatile TUint16*>(iBase + aOffset);
	command.iData = aData;
	command.iWords = aWords;
	command.iSetup = aSetup;
	command.iConfirm = aConfirm;
	command.iBusCon = &EBU_BUSCON(0);
	return iFlashRun(&command);
}

// Every block is locked from power-up
TInt DMediaDriverNor::Unlock(TUint32 aOffset) {
	return NorError(Run(aOffset & ~(iArea.iBlockSize - 1), ENorUnlock, ENorUnlockConfirm, NULL, 0));
}

TInt DMediaDriverNor::Read(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest))
		return KErrArgument;
	TPtrC8 data(reinterpret_cast<const TUint8*>(iBase + I64LOW(aRequest.Pos())), I64LOW(aRequest.Length()));
	return aRequest.WriteRemote(&data, 0);
}

// A buffer program stays inside one write buffer of the chip
TInt DMediaDriverNor::Program(TUint32 aOffset, TUint16* aWords, TInt aLength) {
	while (aLength > 0) {
		TInt chunk = Min(aLength, iWriteBufferSize - (TInt) (aOffset % iWriteBufferSize));
		TInt r = Unlock(aOffset);
		if (r == KErrNone)
			r = NorError(Run(aOffset, ENorProgramBuffer, ENorConfirm, aWords, chunk / sizeof(TUint16)));
		if (r != KErrNone)
			return r;
		aOffset += chunk;
		aWords += chunk / sizeof(TUint16);
		aLength -= chunk;
	}
	return KErrNone;
}

TInt DMediaDriverNor::Write(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest) || ((aRequest.Pos() | aRequest.Length()) & (sizeof(TUint16) - 1)))
		return KErrArgument;
	TUint32 offset = I64LOW(aRequest.Pos());
	TInt length = I64LOW(aRequest.Length());
	for (TInt done = 0; done < length;) {
		TInt chunk = Min(length - done, KNorCopySize);
		TPtr8 data(reinterpret_cast<TUint8*>(iCopy), chunk);
		TInt r = aRequest.ReadRemote(&data, done);
		if (r == KErrNone)
			r = Program(offset + done, iCopy, chunk);
		if (r != KErrNone)
			return r;
		done += chunk;
	}
	return KErrNone;
}

TInt DMediaDriverNor::Format(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest) || (I64LOW(aRequest.Pos()) % iArea.iBlockSize) != 0)
		return KErrArgument;
	TUint32 offset = I64LOW(aRequest.Pos());
	TInt r = Unlock(offset);
	if (r == KErrNone)
		r = NorError(Run(offset, ENorErase, ENorConfirm, NULL, 0));
	if (r != KErrNone)
		return r;
	aRequest.Length() = iArea.iBlockSize;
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
