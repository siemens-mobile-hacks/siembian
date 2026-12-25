#include <kernel/kern_priv.h>
#include <platform.h>
#include <pmb8876_dsp.h>
#include "mdaif.h"

_LIT(KMdaifName, "MdaifDriver");

class DMdaifChannel : public DLogicalChannelBase {
public:
	~DMdaifChannel() {
		if (iBuffers)
			Mdaif::Unmap(iBuffers->iAddress);
		delete iDirectory;
		delete iBuffers;
	}
	TInt DoCreate(TInt, const TDesC8*, const TVersion& aVersion);
	TInt Request(TInt aFunction, TAny* a1, TAny* a2);
private:
	TMdaifMapping iMapping;
	DSharedIoBuffer* iDirectory;
	DSharedIoBuffer* iBuffers;
};

class DMdaifDevice : public DLogicalDevice {
public:
	DMdaifDevice() {
		iVersion = TVersion(1, 0, 1);
		iParseMask = KDeviceAllowInfo;
	}
	TInt Install() {
		return SetName(&KMdaifName);
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Create(DLogicalChannelBase*& aChannel) {
		aChannel = new DMdaifChannel;
		return aChannel ? KErrNone : KErrNoMemory;
	}
};

TInt DMdaifChannel::DoCreate(TInt, const TDesC8*, const TVersion& aVersion) {
	DProcess* process = &Kern::CurrentProcess();
	if (!Mdaif::CheckAccess(process) && !Mdaif::CheckPlayback(process))
		return KErrPermissionDenied;
	if (!iDevice->QueryVersionSupported(aVersion))
		return KErrNotSupported;
	TInt r = Pmb8876Dsp::CheckRuntime();
	if (r != KErrNone)
		return r;
	r = DSharedIoBuffer::New(iBuffers, Kern::RoundToPageSize(KMdaifBufferSize * KMdaifBufferCount), EMapAttrUserRw);
	if (r != KErrNone)
		return r;
	memclr(reinterpret_cast<TAny*>(iBuffers->iAddress), iBuffers->iSize);
	r = iBuffers->UserMap(process);
	if (r != KErrNone)
		return r;

	r = DSharedIoBuffer::New(iDirectory, Kern::RoundToPageSize(sizeof(TMdaifDirectory)), EMapAttrUserRo);
	if (r != KErrNone)
		return r;
	memclr(reinterpret_cast<TAny*>(iDirectory->iAddress), iDirectory->iSize);
	r = iDirectory->UserMap(process);
	if (r != KErrNone)
		return r;
	iMapping.iBase = iBuffers->iAddress;
	iMapping.iDirectory = reinterpret_cast<TMdaifDirectory*>(iDirectory->iAddress);
	return Mdaif::MapDirectory(iMapping);
}

TInt DMdaifChannel::Request(TInt aFunction, TAny* a1, TAny*) {
	DThread* client = &Kern::CurrentThread();
	if (aFunction < 0) {
		TRequestStatus* status = static_cast<TRequestStatus*>(a1);
		Kern::RequestComplete(client, status, KErrNotSupported);
		return KErrNone;
	}
	TInt ownSlot = -1;
	switch (aFunction) {
		case EMdaifMap:
			break;
		case EMdaifMapSecondary:
			ownSlot = KMdaifSecondarySlot;
			break;
		case EMdaifMapPrimary:
			ownSlot = KMdaifPrimarySlot;
			break;
		case EMdaifMapRecording:
			ownSlot = KMdaifRecordingSlot;
			break;
		default:
			return KErrNotSupported;
	}
	if (iBuffers->iUserProcess != &Kern::CurrentProcess())
		return KErrPermissionDenied;

	TMdaifMap map;
	TInt r = Kern::ThreadRawRead(client, a1, &map, sizeof(map));
	if (r != KErrNone)
		return r;
	if (ownSlot >= 0) {
		DProcess* process = &Kern::CurrentProcess();
		TBool allowed = ownSlot == KMdaifRecordingSlot ? Mdaif::CheckAccess(process) : Mdaif::CheckPlayback(process);
		if (!allowed)
			return KErrPermissionDenied;
		if (map.iAddress != KMdaifBufferBase || map.iSize != KMdaifBufferSize || map.iWritable != 1)
			return KErrArgument;
		r = Kern::ThreadRawWrite(client, map.iResult, &iBuffers->iUserAddress, sizeof(TLinAddr));
		return r == KErrNone ? Mdaif::Map(ownSlot, iBuffers->iAddress) : r;
	}
	if (map.iAddress == KMdaifDirectory && !map.iWritable) {
		if (map.iSize != sizeof(TMdaifDirectory))
			return KErrArgument;
		return Kern::ThreadRawWrite(client, map.iResult, &iDirectory->iUserAddress, sizeof(TLinAddr));
	}
	if (!Mdaif::CheckAccess(&Kern::CurrentProcess()))
		return KErrPermissionDenied;
	TUint32 offset = map.iAddress - KMdaifBufferBase;
	if (offset >= KMdaifBufferSize * KMdaifBufferCount || map.iWritable != 1)
		return KErrNotSupported;
	TInt slot = offset / KMdaifBufferSize;
	if (offset % KMdaifBufferSize || map.iSize != Mdaif::BufferSize(slot))
		return KErrArgument;
	TLinAddr address = iBuffers->iUserAddress + offset;
	r = Kern::ThreadRawWrite(client, map.iResult, &address, sizeof(address));
	if (r != KErrNone)
		return r;
	return Mdaif::Map(slot, iBuffers->iAddress);
}

DECLARE_STANDARD_LDD() {
	return new DMdaifDevice;
}
