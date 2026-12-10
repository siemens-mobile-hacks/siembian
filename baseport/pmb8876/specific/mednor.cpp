#include <locmedia.h>
#include <platform.h>
#include <variantmediadef.h>
#include <pmb8876.h>
#include <pmb8876_nor.h>
extern "C" {
#include "flash.h"
#include "flash-driver.h"
}

_LIT(KNorPddName, "Media.Nor");
_LIT(KNorDriveName, NOR_DRIVENAME);
static const TInt KNorDriveNumbers[NOR_DRIVECOUNT] = {NOR_DRIVELIST};
const TInt KNorCopySize = 1024;

// The flash library of the bootloaders compares chips with memcmp, which the kernel does not have
extern "C" int memcmp(const void* aLeft, const void* aRight, unsigned int aSize) {
	return memcompare(static_cast<const TUint8*>(aLeft), aSize, static_cast<const TUint8*>(aRight), aSize);
}

static uint32_t FlashTimeMs() {
	return (TUint64) NKern::TickCount() * NKern::TickPeriod() / 1000;
}

// Erase takes about a second: let the other threads run while the chip works
static void FlashIdle() {
	NKern::Sleep(1);
}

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
// blocks. The commands come from the bootloaders' flash library (CFI probe, Intel, M18 and AMD command sets); the
// EBU keeps the flash write-protected around them.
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
	flash_block_t Block(TUint32 aOffset) const;
	TInt Program(TUint32 aOffset, const TUint8* aData, TInt aLength);
private:
	TNorArea iArea;
	DPlatChunkHw* iChunk;
	TLinAddr iBase;
	flash_chip_t iChip;
	TUint8 iCopy[KNorCopySize];
};

static void OpenWriteWindow() {
	EBU_BUSCON(0) &= ~EBU_BUSCON_WRITE;
}

static void CloseWriteWindow() {
	EBU_BUSCON(0) |= EBU_BUSCON_WRITE;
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
	TInt mapped = iArea.iBase + iArea.iSize - iArea.iBankBase;
	r = DPlatChunkHw::New(iChunk, iArea.iBankBase, mapped, EMapAttrSupRw | EMapAttrFullyBlocking);
	if (r != KErrNone)
		return r;
	iBase = iChunk->LinearAddress() + (iArea.iBase - iArea.iBankBase);

	flash_host_t host = {FlashTimeMs, FlashIdle};
	flash_init(host);
	flash_die_t die;
	iChip.address = iChunk->LinearAddress();
	OpenWriteWindow();
	TBool probed = flash_chip_probe(&iChip, &die);
	CloseWriteWindow();
	if (!probed)
		return KErrNotSupported;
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

flash_block_t DMediaDriverNor::Block(TUint32 aOffset) const {
	flash_block_t block;
	block.chip = &iChip;
	block.space = FLASH_SPACE_MAIN;
	block.address = iBase + (aOffset & ~(iArea.iBlockSize - 1));
	block.size = iArea.iBlockSize;
	return block;
}

TInt DMediaDriverNor::Read(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest))
		return KErrArgument;
	TPtrC8 data(reinterpret_cast<const TUint8*>(iBase + I64LOW(aRequest.Pos())), I64LOW(aRequest.Length()));
	return aRequest.WriteRemote(&data, 0);
}

// A buffer program stays inside one write buffer of the chip
TInt DMediaDriverNor::Program(TUint32 aOffset, const TUint8* aData, TInt aLength) {
	TInt r = KErrNone;
	OpenWriteWindow();
	while (aLength > 0 && r == KErrNone) {
		flash_block_t block = Block(aOffset);
		TUint32 inBlock = iBase + aOffset - block.address;
		TInt chunk = Min(aLength, (TInt) (iChip.write_buffer_size - (aOffset % iChip.write_buffer_size)));
		if (!iChip.driver->block_unlock(&block))
			r = KErrAccessDenied;
		else if (iChip.driver->block_program(&block, inBlock, aData, chunk).status != FLASH_STATUS_DONE)
			r = KErrGeneral;
		aOffset += chunk;
		aData += chunk;
		aLength -= chunk;
	}
	CloseWriteWindow();
	return r;
}

TInt DMediaDriverNor::Write(TLocDrvRequest& aRequest) {
	if (!IsInArea(aRequest) || ((aRequest.Pos() | aRequest.Length()) & (sizeof(TUint16) - 1)))
		return KErrArgument;
	TUint32 offset = I64LOW(aRequest.Pos());
	TInt length = I64LOW(aRequest.Length());
	for (TInt done = 0; done < length;) {
		TInt chunk = Min(length - done, KNorCopySize);
		TPtr8 data(iCopy, chunk);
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
	flash_block_t block = Block(I64LOW(aRequest.Pos()));
	OpenWriteWindow();
	TBool unlocked = iChip.driver->block_unlock(&block);
	TBool erased = unlocked && iChip.driver->block_erase(&block).status == FLASH_STATUS_DONE;
	CloseWriteWindow();
	if (!erased)
		return unlocked ? KErrGeneral : KErrAccessDenied;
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
