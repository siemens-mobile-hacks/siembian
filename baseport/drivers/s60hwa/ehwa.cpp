#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>

_LIT(KHwaName, "Hwa");
_LIT(KCatalogLock, "Hwa catalog");

enum THwaControl {
	EAllocateNode = 4,
	ECreateNode,
	EStopNode,
	EDeleteNode,
	EListen = 0x08000005,
	ECancelListen,
	EExecute,
	EPutMessage = 0x08000014,
	EGetMessage,
	EDetach = 0x04000001,
	ELoadImage = 0x04000002,
	EStartProcessor,
	EAllocateBuffer = 0x0400000a,
	EFreeBuffer,
	EAcquireLoad = 0x0400000d,
	ECreateManager = 0x0400001e,
	EGetDefinition,
	ERegister,
	EUnregister,
	EEnumerate,
	EClearCatalog
};

struct THwaUuid {
	TUint32 iWords[4];
	TBool operator==(const THwaUuid& aOther) const {
		for (TInt i = 0; i < 4; ++i) {
			if (iWords[i] != aOther.iWords[i])
				return EFalse;
		}
		return ETrue;
	}
};

struct THwaKey {
	THwaUuid iUuid;
	TInt iType;
};

struct THwaBatch {
	TInt iCount;
	const TAny* iPath;
	THwaUuid iUuids[64];
	TInt iTypes[64];
};

struct THwaEnumeration {
	TInt iIndex;
	THwaUuid iUuid;
	TInt iType;
};

struct THwaManagerArgs {
	TInt iMutex;
	TUint iManager;
	TUint iThread;
	TInt iCharSize;
};

__ASSERT_COMPILE(sizeof(THwaBatch) == 0x508);
__ASSERT_COMPILE(sizeof(THwaKey) == 20);
__ASSERT_COMPILE(sizeof(THwaEnumeration) == 24);
__ASSERT_COMPILE(sizeof(THwaManagerArgs) == 16);

static const THwaUuid KEapTask = {{0x6130d910, 0x40e41c2b, 0xeb14a494, 0x0e3414b3}};
static const THwaUuid KTestServer = {{0x898fce1d, 0x454f29b6, 0x7f05249e, 0xed92d781}};

struct THwaProcessor {
	TUint32 iFamily;
	TUint32 iType;
	TUint32 iClockRate;
	TUint32 iInternalMemory;
	TUint32 iExternalMemory;
	TUint32 iId;
	TUint32 iRtos;
	TInt32 iMinPriority;
	TInt32 iMaxPriority;
	struct TMapping {
		TUint32 iDspVirtual;
		TUint32 iGppPhysical;
	} iMappings[7];
};

struct THwaNodeArgs {
	TUint32 iPrefix[2];
	TLinAddr iDefinition;
	TUint32 iSuffix[2];
};

__ASSERT_COMPILE(sizeof(THwaProcessor) == 0x5c);
__ASSERT_COMPILE(sizeof(THwaNodeArgs) == 20);

template <class T>
static TInt ReadPackage(const TAny* aDescriptor, T& aValue) {
	TBuf8<sizeof(T) + 1> data;
	TInt r = Kern::ThreadDesRead(&Kern::CurrentThread(), aDescriptor, data, 0, 0);
	if (r != KErrNone)
		return r;
	if (data.Length() != sizeof(T))
		return KErrArgument;
	memcpy(&aValue, data.Ptr(), sizeof(T));
	return KErrNone;
}

const TUint32 KSharedMessage = 0x20000000;
const TInt KEapStreams = 17;
const TInt KEapComponents = 29;
enum TEapCommand { EAddComponent = 0, ERemoveStream = 5 };

struct THwaMessage {
	TUint32 iCommand;
	TUint32 iArgument;
	TUint32 iArgument2;
};

struct THwaMessageArgs {
	TRequestStatus* iStatus;
	TAny* iDescriptor;
};

class DHwaEntry : public DBase {
public:
	THwaKey iKey;
	TUint16 iPath[256];
	TInt iPathLength;
	TInt iRefs;
	DHwaEntry* iNext;
};

class DHwaBuffer : public DBase {
public:
	~DHwaBuffer() {
		delete iMemory;
	}
	DSharedIoBuffer* iMemory;
	DHwaBuffer* iNext;
};

class DHwaChannel;

class DHwaDevice : public DLogicalDevice {
public:
	DHwaDevice() {
		iUnitsMask = 1;
		iParseMask = KDeviceAllowUnit | KDeviceAllowPhysicalDevice;
		iVersion = TVersion(1, 1, 1071);
	}
	~DHwaDevice() {
		if (iLock)
			iLock->Close(NULL);
	}
	TInt Install() {
		TInt r = Kern::MutexCreate(iLock, KCatalogLock, KMutexOrdGeneral1);
		return r == KErrNone ? SetName(&KHwaName) : r;
	}
	void GetCaps(TDes8& aCaps) const {
		aCaps.Zero();
	}
	TInt Create(DLogicalChannelBase*& aChannel);
	DMutex* iLock;
	DHwaChannel* iLoader;
	TUint iLastNode;
	TUint iLastManager;
	DHwaEntry* iFirst;
	DHwaChannel* iManagers;
	TUint16 iTraceMasks[16][4];
};

class DHwaChannel : public DLogicalChannelBase {
public:
	DHwaChannel(DHwaDevice& aFactory) : iFactory(aFactory) {}
	~DHwaChannel();
	TInt DoCreate(TInt, const TDesC8*, const TVersion& aVersion) {
		if (!Kern::CurrentThreadHasCapability(ECapabilityMultimediaDD, __PLATSEC_DIAGNOSTIC_STRING("Hwa DSP bridge")))
			return KErrPermissionDenied;
		return Kern::QueryVersionSupported(iFactory.iVersion, aVersion) ? KErrNone : KErrNotSupported;
	}
	TInt Request(TInt aFunction, TAny* a1, TAny* a2);
private:
	TInt Control(TInt aFunction, TAny* a1, TAny* a2);
	enum TProcessorState { EUnloaded, EPrepared, ERunning };
	TProcessorState iState;
	TBool iHasEapTask;
	THwaProcessor iProcessor;
	TInt StartProcessor(const TAny* aAttributes);
	TInt AllocateBuffer(TAny* aDescriptor, const TAny* aCapacity);
	TInt FreeBuffer(TAny* aDescriptor);
	TInt AllocateNode(const TAny* aArgs, TAny* aHandle);
	TInt ControlNode(TInt aFunction, TAny* aArgs);
	TInt ControlCatalog(TInt aFunction, TAny* aData, TUint aManager);
	void StopNode();
	void DeleteNode();
	TInt ValidateImage(const TUint8* aImage, TUint aSize);
	TInt LoadImage(TAny* aImage, const TInt* aLength);
	TInt ChangeEntries(TBool aRegister, const THwaBatch& aBatch);
	DHwaEntry** Find(const THwaUuid& aUuid, TInt aType);
	void RemoveUnused();
	void ClearCatalog();
	void Detach();
	enum TNodeState { EAbsent, EAllocated, ECreated, EListeningForCommands };
	enum TNodeType { ETestServer, EEapTask };
	TNodeState iNode;
	TNodeType iNodeType;
	TUint iNodeHandle;
	TRequestStatus* iListener;
	DThread* iListenerThread;
	void CompleteListener(TInt aReason);
	TInt PutMessage(const TAny* aDescriptor);
	TInt GetMessage(TAny* aDescriptor);
	TInt EapCommand(const TUint16* aRequest, TUint aBytes);
	TInt TestCommand(const TUint16* aRequest, TUint aBytes);
	TUint32 iComponents[KEapStreams];
	THwaMessage iReplyMessage;
	TBool iReplyPending;
	DSharedIoBuffer* iReplyBuffer;
	TUint16 iReply[7];
	DHwaBuffer* iBuffers;
	DHwaDevice& iFactory;
	DHwaChannel* iNextManager;
	TUint iManager;
};

DHwaEntry** DHwaChannel::Find(const THwaUuid& aUuid, TInt aType) {
	DHwaEntry** link = &iFactory.iFirst;
	while (*link) {
		if ((*link)->iKey.iType == aType && (*link)->iKey.iUuid == aUuid)
			break;
		link = &(*link)->iNext;
	}
	return link;
}

void DHwaChannel::RemoveUnused() {
	DHwaEntry** link = &iFactory.iFirst;
	while (*link) {
		DHwaEntry* entry = *link;
		if (entry->iRefs) {
			link = &entry->iNext;
		} else {
			*link = entry->iNext;
			delete entry;
		}
	}
}

void DHwaChannel::ClearCatalog() {
	while (iFactory.iFirst) {
		DHwaEntry* entry = iFactory.iFirst;
		iFactory.iFirst = entry->iNext;
		delete entry;
	}
}

void DHwaChannel::CompleteListener(TInt aReason) {
	if (iListener) {
		Kern::RequestComplete(iListenerThread, iListener, aReason);
		iListenerThread->Close(NULL);
		iListenerThread = NULL;
	}
}

void DHwaChannel::StopNode() {
	CompleteListener(KErrCancel);
	delete iReplyBuffer;
	iReplyBuffer = NULL;
	iReplyPending = EFalse;
	memclr(iComponents, sizeof(iComponents));
	iNode = EAllocated;
}

void DHwaChannel::DeleteNode() {
	StopNode();
	iNode = EAbsent;
	iNodeHandle = 0;
}

void DHwaChannel::Detach() {
	if (!iManager)
		return;
	if (iFactory.iLoader == this) {
		iFactory.iLoader = NULL;
		iState = EUnloaded;
		for (DHwaChannel* channel = iFactory.iManagers; channel; channel = channel->iNextManager)
			channel->DeleteNode();
		memclr(iFactory.iTraceMasks, sizeof(iFactory.iTraceMasks));
	} else {
		DeleteNode();
	}
	DHwaChannel** link = &iFactory.iManagers;
	while (*link != this)
		link = &(*link)->iNextManager;
	*link = iNextManager;
	iNextManager = NULL;
	iManager = 0;
	while (iBuffers) {
		DHwaBuffer* buffer = iBuffers;
		iBuffers = buffer->iNext;
		delete buffer;
	}
	if (!iFactory.iManagers)
		ClearCatalog();
}

DHwaChannel::~DHwaChannel() {
	NKern::ThreadEnterCS();
	Kern::MutexWait(*iFactory.iLock);
	Detach();
	Kern::MutexSignal(*iFactory.iLock);
	NKern::ThreadLeaveCS();
}

TInt DHwaChannel::ChangeEntries(TBool aRegister, const THwaBatch& aBatch) {
	if (aBatch.iCount < 1 || aBatch.iCount > 64)
		return KErrArgument;
	TUint16 storage[257];
	TPtr8 path(reinterpret_cast<TUint8*>(storage), 0, 257);
	if (aRegister) {
		TInt r = Kern::ThreadDesRead(&Kern::CurrentThread(), aBatch.iPath, path, 0, KChunkShiftBy1);
		if (r != KErrNone)
			return r;
		if (path.Length() > 256)
			return KErrOverflow;
	}
	TInt delta = aRegister ? 1 : -1;
	TInt refStatus = KErrNone;
	DHwaEntry* changed[64];
	TInt count = 0;
	TInt r = KErrNone;
	for (; count < aBatch.iCount; ++count) {
		TInt type = aBatch.iTypes[count];
		if (type < 0 || type > 5) {
			r = KErrArgument;
			break;
		}
		DHwaEntry** link = Find(aBatch.iUuids[count], type);
		if (aRegister && !*link) {
			DHwaEntry* entry = new DHwaEntry;
			if (!entry) {
				r = KErrNoMemory;
				break;
			}
			entry->iKey.iUuid = aBatch.iUuids[count];
			entry->iKey.iType = type;
			entry->iPathLength = path.Length();
			memcpy(entry->iPath, storage, path.Length() * sizeof(TUint16));
			*link = entry;
		}
		if (!*link || (!aRegister && !(*link)->iRefs)) {
			r = KErrArgument;
			break;
		}
		if (aRegister && (*link)->iRefs == KMaxTInt) {
			r = KErrOverflow;
			break;
		}
		changed[count] = *link;
		(*link)->iRefs += delta;
		if (aRegister && (*link)->iRefs > 1)
			refStatus = KErrAlreadyExists;
		if (!aRegister && (*link)->iRefs > 0)
			refStatus = KErrInUse;
	}
	if (r != KErrNone) {
		while (count)
			changed[--count]->iRefs -= delta;
	}
	RemoveUnused();
	if (r == KErrNone && aRegister)
		Kern::Printf("Hwa: registered %d objects", aBatch.iCount);
	return r == KErrNone ? refStatus : r;
}

struct TDoffHeader {
	TUint32 iStringBytes;
	TUint32 iEntry;
	TUint32 iByteOrder;
	TUint32 iSectionNameBytes;
	TUint16 iSymbols;
	TUint16 iLongestName;
	TUint16 iSections;
	TUint16 iTargetSections;
	TUint16 iVersion;
	TUint16 iTarget;
	TUint16 iFlags;
	TInt16 iEntrySection;
	TUint32 iChecksum;
};

struct TDoffVerification {
	TUint32 iTimestamp;
	TUint32 iSections;
	TUint32 iStrings;
	TUint32 iSymbols;
	TUint32 iChecksum;
};

struct TDoffSection {
	TUint32 iName;
	TUint32 iRunAddress;
	TUint32 iLoadAddress;
	TUint32 iSize;
	TUint16 iPage;
	TUint16 iFlags;
	TUint32 iFirstPacket;
	TUint32 iPackets;
};

__ASSERT_COMPILE(sizeof(TDoffHeader) == 36);
__ASSERT_COMPILE(sizeof(TDoffVerification) == 20);
__ASSERT_COMPILE(sizeof(TDoffSection) == 28);

static TBool Checksum(const TUint8* aData, TUint aBytes, TUint32 aCheck) {
	for (TUint i = 0; i < aBytes; i += 4)
		aCheck += *reinterpret_cast<const TUint32*>(aData + i);
	return aCheck == 0xffffffffu;
}

static TInt DecodeProcessor(const TUint8* aData, TUint aBytes, THwaProcessor& aProcessor) {
	TUint32 values[24];
	TUint pos = 0;
	for (TUint i = 0; i < 24; ++i) {
		TUint32 value = 0;
		TUint start = pos;
		while (aBytes - pos >= 2 && !aData[pos] && aData[pos + 1] != 'H') {
			TUint8 ch = aData[pos + 1];
			TUint digit;
			if (ch >= '0' && ch <= '9')
				digit = ch - '0';
			else if (ch >= 'a' && ch <= 'f')
				digit = ch - 'a' + 10;
			else if (ch >= 'A' && ch <= 'F')
				digit = ch - 'A' + 10;
			else
				return KErrCorrupt;
			if (value > (KMaxTUint32 >> 4))
				return KErrCorrupt;
			value = (value << 4) | digit;
			pos += 2;
		}
		if (pos == start || aBytes - pos < 4 || aData[pos] || aData[pos + 1] != 'H' ||
			aData[pos + 2] || aData[pos + 3] != ',')
			return KErrCorrupt;
		values[i] = value;
		pos += 4;
	}
	if (pos != aBytes || values[0] != 0x400)
		return KErrNotSupported;
	aProcessor.iFamily = values[1];
	aProcessor.iType = values[2];
	aProcessor.iClockRate = values[3];
	aProcessor.iInternalMemory = values[4];
	aProcessor.iExternalMemory = values[5];
	aProcessor.iId = values[6];
	aProcessor.iRtos = values[7];
	aProcessor.iMinPriority = values[8];
	aProcessor.iMaxPriority = values[9];
	if (aProcessor.iFamily != 5500 || aProcessor.iType != 5510)
		return KErrNotSupported;
	if (!aProcessor.iClockRate || aProcessor.iMinPriority > aProcessor.iMaxPriority)
		return KErrCorrupt;
	for (TInt i = 0; i < 7; ++i) {
		aProcessor.iMappings[i].iGppPhysical = values[10 + 2 * i];
		aProcessor.iMappings[i].iDspVirtual = values[11 + 2 * i];
	}
	return KErrNone;
}

TInt DHwaChannel::ValidateImage(const TUint8* aImage, TUint aSize) {
	const TDoffHeader& header = *reinterpret_cast<const TDoffHeader*>(aImage);
	const TDoffVerification& verify = *reinterpret_cast<const TDoffVerification*>(aImage + sizeof(header));
	if (!Checksum(aImage, sizeof(header), 0) || !Checksum(aImage + sizeof(header), sizeof(verify), 0))
		return KErrCorrupt;
	if (header.iTarget != 0x9c || header.iByteOrder != 0x00010203 || header.iVersion != 0)
		return KErrNotSupported;
	TUint offset = sizeof(header) + sizeof(verify);
	if (!header.iStringBytes || header.iStringBytes > aSize - offset || (header.iStringBytes & 3))
		return KErrCorrupt;
	const TUint8* strings = aImage + offset;
	if (!Checksum(strings, header.iStringBytes, verify.iStrings) || header.iSectionNameBytes > header.iStringBytes)
		return KErrCorrupt;
	offset += header.iStringBytes;
	TUint sectionBytes = header.iSections * sizeof(TDoffSection);
	if (sectionBytes > aSize - offset || !Checksum(aImage + offset, sectionBytes, verify.iSections))
		return KErrCorrupt;
	const TDoffSection* sections = reinterpret_cast<const TDoffSection*>(aImage + offset);
	offset += sectionBytes;
	TUint symbolBytes = header.iSymbols * 12;
	if (symbolBytes > aSize - offset || !Checksum(aImage + offset, symbolBytes, verify.iSymbols))
		return KErrCorrupt;
	offset += symbolBytes;
	const TUint8* catalog = NULL;
	TUint catalogBytes = 0;
	for (TInt i = 0; i < header.iSections; ++i) {
		const TDoffSection& section = sections[i];
		if (section.iName >= header.iSectionNameBytes)
			return KErrCorrupt;
		if (!section.iPackets)
			continue;
		if (section.iFirstPacket < offset || section.iFirstPacket > aSize || (section.iFirstPacket & 3))
			return KErrCorrupt;
		offset = section.iFirstPacket;
		for (TUint j = 0; j < section.iPackets; ++j) {
			if (aSize - offset < 12)
				return KErrCorrupt;
			const TUint32* packet = reinterpret_cast<const TUint32*>(aImage + offset);
			TUint available = aSize - offset - 12;
			if (packet[1] > available)
				return KErrCorrupt;
			TUint padded = (packet[1] + 3) & ~3u;
			if (padded > available || packet[0] > (available - padded) / 12)
				return KErrCorrupt;
			TUint bytes = 12 + padded + packet[0] * 12;
			if (!Checksum(aImage + offset, bytes, 0))
				return KErrCorrupt;
			offset += bytes;
		}
		_LIT8(KRegister, ".dcd_register");
		if (TUint(KRegister().Length()) < header.iSectionNameBytes - section.iName &&
			TPtrC8(strings + section.iName, KRegister().Length()) == KRegister &&
			strings[section.iName + KRegister().Length()] == 0) {
			if (catalog || section.iPackets != 1)
				return KErrNotSupported;
			const TUint32* packet = reinterpret_cast<const TUint32*>(aImage + section.iFirstPacket);
			catalog = reinterpret_cast<const TUint8*>(packet + 3);
			catalogBytes = packet[1];
		}
	}
	const TUint recordBytes = 39 * 2;
	if (!catalog || !catalogBytes || catalogBytes % recordBytes)
		return KErrCorrupt;
	const TUint32* processor = NULL;
	TBool testServer = EFalse;
	TBool eapTask = EFalse;
	for (TUint pos = 0; pos < catalogBytes; pos += recordBytes) {
		TBuf8<39> record;
		for (TUint i = 0; i < recordBytes; i += 2) {
			if (catalog[pos + i])
				return KErrCorrupt;
			record.Append(catalog[pos + i + 1]);
		}
		if (record[36] != ':' || record[37] < '0' || record[37] > '5' || record[38] != ',')
			return KErrCorrupt;
		TBool found = EFalse;
		for (DHwaEntry* entry = iFactory.iFirst; entry && !found; entry = entry->iNext) {
			if (entry->iKey.iType != record[37] - '0')
				continue;
			const THwaUuid& uuid = entry->iKey.iUuid;
			const TUint8* uuidBytes = reinterpret_cast<const TUint8*>(&uuid);
			TBuf8<37> name;
			const TUint8 order[] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
			const char digits[] = "0123456789ABCDEF";
			name.Append('.');
			for (TUint k = 0; k < sizeof(order); ++k) {
				if (k == 4 || k == 6 || k == 8 || k == 10)
					name.Append('_');
				TUint8 value = uuidBytes[order[k]];
				name.Append(digits[value >> 4]);
				name.Append(digits[value & 15]);
			}
			if (name.Mid(1) != record.Left(36))
				continue;
			for (TInt j = 0; j < header.iSections; ++j) {
				TUint at = sections[j].iName;
				if (sections[j].iPackets && header.iSectionNameBytes - at > 37 &&
					strings[at + 37] == 0 && TPtrC8(strings + at, 37) == name) {
					if (entry->iKey.iType == 1) {
						if (processor || sections[j].iPackets != 1)
							return KErrNotSupported;
						processor = reinterpret_cast<const TUint32*>(aImage + sections[j].iFirstPacket);
					}
					found = ETrue;
					break;
				}
			}
			if (found && entry->iKey.iType == 0) {
				if (uuid == KTestServer)
					testServer = ETrue;
				if (uuid == KEapTask)
					eapTask = ETrue;
			}
		}
		if (!found)
			return KErrNotFound;
	}
	if (!processor || !testServer)
		return KErrNotSupported;
	TInt r = DecodeProcessor(reinterpret_cast<const TUint8*>(processor + 3), processor[1], iProcessor);
	if (r != KErrNone)
		return r;
	iHasEapTask = eapTask;
	return KErrNone;
}

TInt DHwaChannel::LoadImage(TAny* aImage, const TInt* aLength) {
	if (iFactory.iLoader != this)
		return KErrNotReady;
	if (iState != EUnloaded)
		return KErrInUse;
	TInt size;
	DThread* client = &Kern::CurrentThread();
	TInt r = Kern::ThreadRawRead(client, aLength, &size, sizeof(size));
	if (r != KErrNone)
		return r;
	if (size < TInt(sizeof(TDoffHeader) + sizeof(TDoffVerification)))
		return KErrCorrupt;
	TUint8* image = static_cast<TUint8*>(Kern::Alloc(size));
	if (!image)
		return KErrNoMemory;
	r = Kern::ThreadRawRead(client, aImage, image, size);
	if (r == KErrNone)
		r = ValidateImage(image, size);
	Kern::Free(image);
	if (r == KErrNone) {
		iState = EPrepared;
		Kern::Printf("Hwa: processor image prepared (%d bytes)", size);
	}
	return r;
}

TInt DHwaChannel::StartProcessor(const TAny* aAttributes) {
	if (iState != EPrepared)
		return KErrNotReady;
	THwaProcessor attributes;
	TInt r = Kern::ThreadRawRead(&Kern::CurrentThread(), aAttributes, &attributes, sizeof(attributes));
	if (r != KErrNone)
		return r;
	if (TPckgC<THwaProcessor>(attributes) != TPckgC<THwaProcessor>(iProcessor))
		return KErrArgument;
	r = Pmb8876Dsp::CheckRuntime();
	if (r != KErrNone)
		return r;
	iState = ERunning;
	Kern::Printf("Hwa: processor running");
	return KErrNone;
}

TInt DHwaChannel::EapCommand(const TUint16* aRequest, TUint aBytes) {
	if (aRequest[0] != EAddComponent && aRequest[0] != ERemoveStream)
		return KErrNotSupported;
	if (aBytes < 4 || aRequest[1] >= KEapStreams)
		return KErrArgument;
	TUint stream = aRequest[1];
	if (aRequest[0] == ERemoveStream) {
		if (aBytes != 4)
			return KErrArgument;
		if (!iComponents[stream])
			return KErrNotFound;
		iComponents[stream] = 0;
		return KErrNone;
	}
	if (aBytes != 16 || !aRequest[5] || aRequest[5] > 2)
		return KErrArgument;
	if (aRequest[2] || aRequest[3] || aRequest[4])
		return KErrNotSupported;
	TUint32 components = 0;
	for (TInt i = 0; i < aRequest[5]; ++i) {
		TUint id = aRequest[6 + i];
		if (id >= KEapComponents || (components & (1u << id)))
			return KErrArgument;
		components |= 1u << id;
	}
	for (TInt i = 0; i < KEapStreams; ++i) {
		if (components & iComponents[i])
			return KErrInUse;
	}
	if (iComponents[stream])
		return KErrInUse;
	iComponents[stream] = components;
	return KErrNone;
}

TInt DHwaChannel::GetMessage(TAny* aDescriptor) {
	if (!iReplyPending)
		return KErrNotReady;
	if (iReplyMessage.iCommand == KSharedMessage)
		memcpy(reinterpret_cast<TAny*>(iReplyBuffer->iAddress), iReply, iReplyMessage.iArgument2);
	DThread* client = &Kern::CurrentThread();
	TPtrC8 descriptor(reinterpret_cast<const TUint8*>(&iReplyMessage), sizeof(iReplyMessage));
	TInt r = Kern::ThreadDesWrite(client, aDescriptor, descriptor, 0, 0, client);
	if (r == KErrNone)
		iReplyPending = EFalse;
	return r;
}

TInt DHwaChannel::PutMessage(const TAny* aDescriptor) {
	if (iReplyPending)
		return KErrInUse;
	DThread* client = &Kern::CurrentThread();
	THwaMessage message;
	TInt r = ReadPackage(aDescriptor, message);
	if (r != KErrNone)
		return r;
	TUint16 request[8];
	TUint bytes = sizeof(message);
	if (message.iCommand == KSharedMessage) {
		bytes = message.iArgument2;
		if (bytes < 2 || (bytes & 1) || message.iArgument > KMaxTUint32 - bytes)
			return KErrArgument;
		DHwaBuffer* buffer = iBuffers;
		TLinAddr address = 0;
		while (buffer && !address) {
			if (buffer->iMemory->iUserProcess == client->iOwningProcess)
				address = buffer->iMemory->UserToKernel(message.iArgument, bytes);
			buffer = buffer->iNext;
		}
		if (!address)
			return KErrArgument;
		memcpy(request, reinterpret_cast<const TAny*>(address), bytes < sizeof(request) ? bytes : sizeof(request));
	} else {
		memcpy(request, &message, bytes);
	}
	if (iNodeType == EEapTask) {
		if (message.iCommand != KSharedMessage)
			return KErrNotSupported;
		r = EapCommand(request, bytes);
		if (r != KErrNone)
			return r;
		iReplyMessage.iCommand = 0;
		iReplyMessage.iArgument = message.iArgument;
		iReplyMessage.iArgument2 = request[0];
	} else {
		r = TestCommand(request, bytes);
		if (r != KErrNone)
			return r;
		iReplyMessage.iCommand = KSharedMessage;
		iReplyMessage.iArgument = iReplyBuffer->iUserAddress;
	}
	iReplyPending = ETrue;
	CompleteListener(KErrCompletion);
	return KErrNone;
}

TInt DHwaChannel::TestCommand(const TUint16* aRequest, TUint aBytes) {
	switch (aRequest[0] & 0xff) {
		case 0xd1:
			if (aBytes < 4)
				return KErrArgument;
			iReply[0] = 0x01d2;
			iReply[1] = aRequest[1];
			iReply[2] = 4;
			memcpy(iReply + 3, iFactory.iTraceMasks[aRequest[1] & 15], 4 * sizeof(TUint16));
			iReplyMessage.iArgument2 = sizeof(iReply);
			break;
		case 0xd3: {
			if (aBytes < 8)
				return KErrArgument;
			TUint group = aRequest[2];
			TUint count = aRequest[3];
			iReply[0] = 0x01d4;
			if (group < 0x2000 || group >= 0x2008) {
				iReply[1] = 2;
			} else if (!count || count > 4) {
				iReply[1] = 1;
			} else {
				if (aBytes < (4 + count) * sizeof(TUint16))
					return KErrArgument;
				memcpy(iFactory.iTraceMasks[group & 15], aRequest + 4, count * sizeof(TUint16));
				iReply[1] = 0;
			}
			iReplyMessage.iArgument2 = 2 * sizeof(TUint16);
			break;
		}
		default:
			Kern::Printf("Hwa: unsupported TestServer message %04x", aRequest[0]);
			return KErrNotSupported;
	}
	return KErrNone;
}

TInt DHwaChannel::AllocateBuffer(TAny* aDescriptor, const TAny* aCapacity) {
	DThread* client = &Kern::CurrentThread();
	if (!iManager)
		return KErrNotReady;
	TInt size;
	TInt r = ReadPackage(aCapacity, size);
	if (r != KErrNone)
		return r;
	if (size <= 0 || Kern::RoundToPageSize(size) != TUint(size))
		return KErrArgument;
	DHwaBuffer* buffer = new DHwaBuffer;
	if (!buffer)
		return KErrNoMemory;
	r = DSharedIoBuffer::New(buffer->iMemory, size, EMapAttrCachedMax);
	if (r == KErrNone) {
		memset(reinterpret_cast<TAny*>(buffer->iMemory->iAddress), 0, size);
		r = buffer->iMemory->UserMap(client->iOwningProcess);
	}
	if (r == KErrNone) {
		TPtr8 descriptor(reinterpret_cast<TUint8*>(buffer->iMemory->iUserAddress), 0, size);
		r = Kern::ThreadRawWrite(client, aDescriptor, &descriptor, sizeof(descriptor));
	}
	if (r != KErrNone) {
		delete buffer;
		return r;
	}
	buffer->iNext = iBuffers;
	iBuffers = buffer;
	Kern::Printf("Hwa: mapped buffer of %d bytes", size);
	return KErrNone;
}

TInt DHwaChannel::FreeBuffer(TAny* aDescriptor) {
	DThread* client = &Kern::CurrentThread();
	TInt length, capacity;
	TUint8* address;
	TInt r = Kern::ThreadGetDesInfo(client, aDescriptor, length, capacity, address, ETrue);
	if (r != KErrNone)
		return r;
	DHwaBuffer** link = &iBuffers;
	while (*link) {
		DHwaBuffer* buffer = *link;
		if (buffer->iMemory->iUserAddress == reinterpret_cast<TLinAddr>(address) &&
			buffer->iMemory->iUserProcess == client->iOwningProcess) {
			*link = buffer->iNext;
			delete buffer;
			return KErrNone;
		}
		link = &buffer->iNext;
	}
	return KErrNotFound;
}

TInt DHwaChannel::AllocateNode(const TAny* aArgs, TAny* aHandle) {
	DThread* client = &Kern::CurrentThread();
	if (!iFactory.iLoader || iFactory.iLoader->iState != ERunning)
		return KErrNotReady;
	if (iNode != EAbsent)
		return KErrInUse;
	THwaNodeArgs args;
	TInt r = ReadPackage(aArgs, args);
	if (r != KErrNone)
		return r;
	if (!args.iDefinition || args.iDefinition > KMaxTUint32 - 0xbe8)
		return KErrArgument;
	THwaUuid uuid;
	r = Kern::ThreadRawRead(client, reinterpret_cast<const TAny*>(args.iDefinition + 0xbc0), &uuid, sizeof(uuid));
	if (r != KErrNone)
		return r;
	Kern::Printf("Hwa: allocate node %08x %08x %08x %08x", uuid.iWords[0], uuid.iWords[1], uuid.iWords[2], uuid.iWords[3]);
	if (!*Find(uuid, 0))
		return KErrNotSupported;
	TNodeType type;
	if (uuid == KTestServer) {
		type = ETestServer;
	} else if (uuid == KEapTask && iFactory.iLoader->iHasEapTask) {
		type = EEapTask;
	} else {
		return KErrNotSupported;
	}
	if (!iBuffers)
		return KErrNotReady;
	if (++iFactory.iLastNode == 0)
		++iFactory.iLastNode;
	r = Kern::ThreadRawWrite(client, aHandle, &iFactory.iLastNode, sizeof(TUint));
	if (r == KErrNone) {
		iNodeHandle = iFactory.iLastNode;
		iNodeType = type;
		iNode = EAllocated;
	}
	return r;
}

TInt DHwaChannel::ControlNode(TInt aFunction, TAny* aArgs) {
	DThread* client = &Kern::CurrentThread();
	switch (aFunction) {
		case ECreateNode:
		case EExecute:
		case EStopNode: {
			TRequestStatus* status = static_cast<TRequestStatus*>(aArgs);
			if (!status)
				return KErrArgument;
			if (aFunction == ECreateNode) {
				if (iNode != EAllocated)
					return KErrNotReady;
				iNode = ECreated;
			} else if (aFunction == EExecute) {
				if (iNode != ECreated || !iBuffers)
					return KErrNotReady;
				TInt r = DSharedIoBuffer::New(iReplyBuffer, Kern::RoundToPageSize(sizeof(iReply)), EMapAttrCachedMax);
				if (r == KErrNone) {
					memset(reinterpret_cast<TAny*>(iReplyBuffer->iAddress), 0, iReplyBuffer->iSize);
					r = iReplyBuffer->UserMap(client->iOwningProcess);
				}
				if (r != KErrNone) {
					delete iReplyBuffer;
					iReplyBuffer = NULL;
					return r;
				}
				iNode = EListeningForCommands;
			} else {
				StopNode();
			}
			Kern::RequestComplete(client, status, KErrNone);
			Kern::Printf("Hwa: node %u control %08x completed", iNodeHandle, aFunction);
			return KErrNone;
		}
		case EPutMessage:
		case EGetMessage: {
			if (iNode != EListeningForCommands)
				return KErrNotReady;
			THwaMessageArgs args;
			TInt r = Kern::ThreadRawRead(client, aArgs, &args, sizeof(args));
			if (r != KErrNone)
				return r;
			if (!args.iStatus)
				return KErrArgument;
			if (iReplyBuffer->iUserProcess != client->iOwningProcess)
				return KErrAccessDenied;
			r = aFunction == EPutMessage ? PutMessage(args.iDescriptor) : GetMessage(args.iDescriptor);
			Kern::RequestComplete(client, args.iStatus, r);
			return KErrNone;
		}
		case EListen: {
			if (iNode != EListeningForCommands)
				return KErrNotReady;
			if (iListener)
				return KErrInUse;
			struct TListenArgs { TRequestStatus* iStatus; TUint iMask; } args;
			TInt r = Kern::ThreadRawRead(client, aArgs, &args, sizeof(args));
			if (r != KErrNone)
				return r;
			if (!args.iStatus)
				return KErrArgument;
			r = client->Open();
			if (r != KErrNone)
				return r;
			iListener = args.iStatus;
			iListenerThread = client;
			if (iReplyPending)
				CompleteListener(KErrCompletion);
			Kern::Printf("Hwa: node listener armed");
			return KErrNone;
		}
		case ECancelListen:
			CompleteListener(KErrCancel);
			return KErrNone;
		case EDeleteNode:
			DeleteNode();
			return KErrNone;
	}
	return KErrNotSupported;
}

TInt DHwaChannel::ControlCatalog(TInt aFunction, TAny* aData, TUint aManager) {
	DThread* client = &Kern::CurrentThread();
	if (!iManager || aManager != iManager)
		return KErrBadHandle;
	if (aFunction == ERegister || aFunction == EUnregister) {
		THwaBatch* batch = static_cast<THwaBatch*>(Kern::Alloc(sizeof(THwaBatch)));
		if (!batch)
			return KErrNoMemory;
		TInt r = Kern::ThreadRawRead(client, aData, batch, sizeof(*batch));
		if (r == KErrNone)
			r = ChangeEntries(aFunction == ERegister, *batch);
		Kern::Free(batch);
		return r;
	}
	if (aFunction == EEnumerate) {
		THwaEnumeration query;
		TInt r = Kern::ThreadRawRead(client, aData, &query, sizeof(query));
		if (r != KErrNone)
			return r;
		if (query.iIndex < 0)
			return KErrArgument;
		TInt index = 0;
		for (DHwaEntry* entry = iFactory.iFirst; entry; entry = entry->iNext) {
			if (entry->iKey.iType == query.iType && index++ == query.iIndex) {
				query.iUuid = entry->iKey.iUuid;
				Kern::Printf("Hwa: enumerate type %d index %d uuid %08x", query.iType, query.iIndex, query.iUuid.iWords[0]);
				return Kern::ThreadRawWrite(client, aData, &query, sizeof(query));
			}
		}
		return KErrNotFound;
	}
	THwaKey key;
	TInt r = Kern::ThreadRawRead(client, aData, &key, sizeof(key));
	if (r != KErrNone)
		return r;
	DHwaEntry* entry = *Find(key.iUuid, key.iType);
	if (!entry)
		return KErrArgument;
	TPtrC8 path(reinterpret_cast<const TUint8*>(entry->iPath), entry->iPathLength);
	r = Kern::ThreadDesWrite(client, static_cast<TUint8*>(aData) + sizeof(key), path, 0, KChunkShiftBy1, client);
	if (r == KErrNone)
		Kern::Printf("Hwa: definition %08x, path length %d", key.iUuid.iWords[0], path.Length());
	return r;
}

TInt DHwaChannel::Control(TInt aFunction, TAny* a1, TAny* a2) {
	DThread* client = &Kern::CurrentThread();
	switch (aFunction) {
		case ECreateManager: {
			THwaManagerArgs args;
			TInt r = Kern::ThreadRawRead(client, a1, &args, sizeof(args));
			if (r != KErrNone)
				return r;
			if (iManager)
				return KErrInUse;
			if (++iFactory.iLastManager == 0)
				++iFactory.iLastManager;
			args.iManager = iFactory.iLastManager;
			args.iCharSize = 2;
			r = Kern::ThreadRawWrite(client, a1, &args, sizeof(args));
			if (r == KErrNone) {
				iManager = args.iManager;
				iNextManager = iFactory.iManagers;
				iFactory.iManagers = this;
			}
			return r;
		}
		case EDetach:
			Detach();
			return KErrNone;
		case EAcquireLoad:
			if (!iManager)
				return KErrNotReady;
			if (iFactory.iLoader)
				return KErrInUse;
			iFactory.iLoader = this;
			return KErrNone;
		case EClearCatalog:
			if (!iManager || reinterpret_cast<TUint>(a1) != iManager)
				return KErrBadHandle;
			ClearCatalog();
			return KErrNone;
		case EAllocateBuffer:
			return AllocateBuffer(a1, a2);
		case EFreeBuffer:
			return FreeBuffer(a1);
		case EAllocateNode:
			return AllocateNode(a1, a2);
		case ECreateNode:
		case EExecute:
		case EStopNode:
		case EPutMessage:
		case EGetMessage:
		case EListen:
		case ECancelListen:
		case EDeleteNode:
			if (!iNodeHandle || reinterpret_cast<TUint>(a1) != iNodeHandle)
				return KErrBadHandle;
			return ControlNode(aFunction, a2);
		case ELoadImage:
			return LoadImage(a1, static_cast<const TInt*>(a2));
		case EStartProcessor:
			return StartProcessor(a1);
		case ERegister:
		case EUnregister:
		case EEnumerate:
		case EGetDefinition:
			return ControlCatalog(aFunction, a1, reinterpret_cast<TUint>(a2));
	}
	return KErrNotSupported;
}

TInt DHwaChannel::Request(TInt aFunction, TAny* a1, TAny* a2) {
	NKern::ThreadEnterCS();
	Kern::MutexWait(*iFactory.iLock);
	TInt r = Control(aFunction, a1, a2);
	if (r != KErrNone || aFunction == ECreateManager)
		Kern::Printf("Hwa: channel %08x control %08x manager %08x result %d", this, aFunction, iManager, r);
	Kern::MutexSignal(*iFactory.iLock);
	NKern::ThreadLeaveCS();
	return r;
}

TInt DHwaDevice::Create(DLogicalChannelBase*& aChannel) {
	aChannel = new DHwaChannel(*this);
	return aChannel ? KErrNone : KErrNoMemory;
}

DECLARE_STANDARD_LDD() {
	return new DHwaDevice;
}
