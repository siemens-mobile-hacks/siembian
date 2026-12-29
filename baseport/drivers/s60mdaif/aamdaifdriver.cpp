#include <kernel/kern_priv.h>
#include <platform.h>
#include <audioengine.h>
#include "mdaif.h"

_LIT(KMdaifName, "MdaifDriver");

class DMdaifChannel : public DLogicalChannel {
public:
	~DMdaifChannel();
	TInt DoCreate(TInt aUnit, const TDesC8* aInfo, const TVersion& aVersion);
	void HandleMsg(TMessageBase* aMessage);
private:
	TInt CreateBuffers(DProcess* aProcess);
	TInt Map(DThread* aClient, TInt aFunction, const TAny* aRequest);
	TInt MapDirectory(DThread* aClient, const TMdaifMap& aMap);
	TInt MapOwnSlot(DThread* aClient, const TMdaifMap& aMap, TInt aSlot);
	TInt MapSlot(DThread* aClient, const TMdaifMap& aMap);
	TMdaifMapping iMapping;
	TBool iDirectoryMapped;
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

DMdaifChannel::~DMdaifChannel() {
	delete iDirectory;
	delete iBuffers;
}

TInt DMdaifChannel::DoCreate(TInt /*aUnit*/, const TDesC8* /*aInfo*/, const TVersion& aVersion) {
	DProcess* process = &Kern::CurrentProcess();
	if (!Mdaif::CheckAccess(process) && !Mdaif::CheckPlayback(process))
		return KErrPermissionDenied;
	if (!iDevice->QueryVersionSupported(aVersion))
		return KErrNotSupported;
	TInt r = Audio::CheckRuntime();
	if (r == KErrNone)
		r = CreateBuffers(process);
	if (r != KErrNone)
		return r;
	SetDfcQ(AudioEngine::DfcQ());
	iMsgQ.Receive();
	return KErrNone;
}

TInt DMdaifChannel::CreateBuffers(DProcess* aProcess) {
	TInt r = DSharedIoBuffer::New(iBuffers, Kern::RoundToPageSize(KMdaifBufferSize * KMdaifBufferCount), EMapAttrUserRw);
	if (r != KErrNone)
		return r;
	memclr(reinterpret_cast<TAny*>(iBuffers->iAddress), iBuffers->iSize);
	r = iBuffers->UserMap(aProcess);
	if (r != KErrNone)
		return r;
	r = DSharedIoBuffer::New(iDirectory, Kern::RoundToPageSize(sizeof(TMdaifDirectory)), EMapAttrUserRo);
	if (r != KErrNone)
		return r;
	memclr(reinterpret_cast<TAny*>(iDirectory->iAddress), iDirectory->iSize);
	return iDirectory->UserMap(aProcess);
}

void DMdaifChannel::HandleMsg(TMessageBase* aMessage) {
	TThreadMessage& msg = *static_cast<TThreadMessage*>(aMessage);
	TInt id = msg.iValue;
	if (id == TInt(ECloseMsg)) {
		Mdaif::Unmap(iBuffers->iAddress);
		msg.Complete(KErrNone, EFalse);
		return;
	}
	if (id == KMaxTInt) {
		msg.Complete(KErrNone, ETrue);
		return;
	}
	if (id < 0) {
		TRequestStatus* status = static_cast<TRequestStatus*>(msg.Ptr0());
		Kern::RequestComplete(msg.Client(), status, KErrNotSupported);
		msg.Complete(KErrNone, ETrue);
		return;
	}
	msg.Complete(Map(msg.Client(), id, msg.Ptr0()), ETrue);
}

TInt DMdaifChannel::Map(DThread* aClient, TInt aFunction, const TAny* aRequest) {
	if (aFunction < EMdaifMap || aFunction > EMdaifMapRecording)
		return KErrNotSupported;
	if (iBuffers->iUserProcess != aClient->iOwningProcess)
		return KErrPermissionDenied;
	TMdaifMap map;
	TInt r = Kern::ThreadRawRead(aClient, aRequest, &map, sizeof(map));
	if (r != KErrNone)
		return r;
	switch (aFunction) {
		case EMdaifMapSecondary:
			return MapOwnSlot(aClient, map, KMdaifSecondarySlot);
		case EMdaifMapPrimary:
			return MapOwnSlot(aClient, map, KMdaifPrimarySlot);
		case EMdaifMapRecording:
			return MapOwnSlot(aClient, map, KMdaifRecordingSlot);
		default:
			return map.iAddress == KMdaifDirectory && !map.iWritable ? MapDirectory(aClient, map) : MapSlot(aClient, map);
	}
}

TInt DMdaifChannel::MapDirectory(DThread* aClient, const TMdaifMap& aMap) {
	if (aMap.iSize != sizeof(TMdaifDirectory))
		return KErrArgument;
	TInt r = Kern::ThreadRawWrite(aClient, aMap.iResult, &iDirectory->iUserAddress, sizeof(TLinAddr));
	if (r != KErrNone || iDirectoryMapped)
		return r;
	iMapping.iBase = iBuffers->iAddress;
	iMapping.iDirectory = reinterpret_cast<TMdaifDirectory*>(iDirectory->iAddress);
	Mdaif::MapDirectory(iMapping);
	iDirectoryMapped = ETrue;
	return KErrNone;
}

TInt DMdaifChannel::MapOwnSlot(DThread* aClient, const TMdaifMap& aMap, TInt aSlot) {
	DProcess* process = aClient->iOwningProcess;
	TBool allowed = aSlot == KMdaifRecordingSlot ? Mdaif::CheckAccess(process) : Mdaif::CheckPlayback(process);
	if (!allowed)
		return KErrPermissionDenied;
	if (aMap.iAddress != KMdaifBufferBase || aMap.iSize != KMdaifBufferSize || aMap.iWritable != 1)
		return KErrArgument;
	TInt r = Kern::ThreadRawWrite(aClient, aMap.iResult, &iBuffers->iUserAddress, sizeof(TLinAddr));
	return r == KErrNone ? Mdaif::Map(aSlot, iBuffers->iAddress) : r;
}

TInt DMdaifChannel::MapSlot(DThread* aClient, const TMdaifMap& aMap) {
	if (!Mdaif::CheckAccess(aClient->iOwningProcess))
		return KErrPermissionDenied;
	TUint32 offset = aMap.iAddress - KMdaifBufferBase;
	if (offset >= KMdaifBufferSize * KMdaifBufferCount || aMap.iWritable != 1)
		return KErrNotSupported;
	TInt slot = offset / KMdaifBufferSize;
	if (offset % KMdaifBufferSize || aMap.iSize != Mdaif::BufferSize(slot))
		return KErrArgument;
	TLinAddr address = iBuffers->iUserAddress + offset;
	TInt r = Kern::ThreadRawWrite(aClient, aMap.iResult, &address, sizeof(address));
	return r == KErrNone ? Mdaif::Map(slot, iBuffers->iAddress) : r;
}

DECLARE_STANDARD_LDD() {
	return new DMdaifDevice;
}
