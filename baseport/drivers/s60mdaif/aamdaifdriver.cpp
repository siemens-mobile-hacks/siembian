#include <kernel/kern_priv.h>
#include <platform.h>
#include <pmb8876_dsp.h>
#include "mdaif.h"

_LIT(KMdaifName, "MdaifDriver");

const TUint32 KMdaifDirectory = 0x08000000;

enum TMdaifControl {
	EMdaifMap = 2
};

struct TMdaifMap {
	TUint32 iAddress;
	TUint32 iSize;
	TLinAddr* iResult;
	TUint32 iWritable;
};

__ASSERT_COMPILE(sizeof(TMdaifMap) == 16);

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
	if (!Mdaif::CheckAccess(process))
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
	if (aFunction != EMdaifMap)
		return KErrNotSupported;
	if (iBuffers->iUserProcess != &Kern::CurrentProcess())
		return KErrPermissionDenied;

	TMdaifMap map;
	TInt r = Kern::ThreadRawRead(client, a1, &map, sizeof(map));
	if (r != KErrNone)
		return r;
	if (map.iAddress == KMdaifDirectory && !map.iWritable) {
		if (map.iSize != sizeof(TMdaifDirectory))
			return KErrArgument;
		return Kern::ThreadRawWrite(client, map.iResult, &iDirectory->iUserAddress, sizeof(TLinAddr));
	}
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
