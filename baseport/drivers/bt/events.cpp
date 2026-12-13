#include "events.h"
#include "wire.h"

static TUint Word(const TUint8* aData) {
	return aData[0] | (aData[1] << 8);
}

static TUint DeviceClass(const TUint8* aData) {
	return Word(aData) | (aData[2] << 16);
}

static TUint64 FeatureMask(const TUint8* aData) {
	TUint64 mask = 0;
	for (TInt i = 7; i >= 0; --i)
		mask = (mask << 8) | aData[i];
	return mask;
}

static TDeviceAddress DeviceAddress(const TUint8* aData) {
	TDeviceAddress address = {};
	for (TInt i = 0; i < 6; ++i)
		address.iBytes[i] = aData[5 - i];
	return address;
}

static TVersionInfo LmpVersion(const TWireVersion& aData) {
	TVersionInfo version = { aData.iVersion, aData.iManufacturer, aData.iSubversion };
	return version;
}

static TPtrC8 DeviceName(const TDesC8& aData) {
	TInt end = aData.Locate(0);
	return end < 0 ? TPtrC8(aData) : aData.Left(end);
}

void MHciObserver::Rejected(TUint aOpcode, TInt aStatus) {
	switch (aOpcode) {
		case EOpInquiry:
			return InquiryComplete(aStatus, 0);
		case EOpCreateConnection:
		case EOpAddSco: {
			TConnection connection = {};
			connection.iType = aOpcode == EOpCreateConnection ? 1 : 0;
			return Connected(aStatus, connection);
		}
		case EOpDisconnect:
			return Disconnected(aStatus, KUnknownHandle, aStatus);
		case EOpAuthenticate:
			return Authenticated(aStatus, KUnknownHandle);
		case EOpEncrypt:
			return Encryption(aStatus, KUnknownHandle, 0);
		case EOpRemoteName:
			return RemoteName(aStatus, TDeviceAddress(), KNullDesC8);
		case EOpRemoteFeatures:
			return RemoteFeatures(aStatus, KUnknownHandle, 0);
		case EOpRemoteVersion:
			return RemoteVersion(aStatus, KUnknownHandle, TVersionInfo());
		case EOpReadClockOffset:
			return ClockOffset(aStatus, KUnknownHandle, 0);
		case EOpSetupSync:
			return SyncConnected(aStatus, 0, TDeviceAddress(), 0, 0, 0, 0, 0, 0);
		default:
			return CommandError(aStatus, aOpcode);
	}
}

static TInt MinimumReply(TUint aOpcode) {
	switch (aOpcode) {
		case EOpWriteKeys:
		case EOpReadScan:
		case EOpReadAuthentication:
		case EOpReadEncryption:
		case EOpSupportedCodes:
		case EOpReadAfhMode:
		case EOpCountry:
			return 1;
		case EOpLinkPolicy:
		case EOpFlushed:
		case EOpDeleteKeys:
		case EOpReadAcceptTimeout:
		case EOpReadPageTimeout:
		case EOpReadVoice:
			return 2;
		case EOpRole:
		case EOpReadClass:
			return 3;
		case EOpReadKeys:
			return 4;
		case EOpReadName:
			return 248;
		case EOpReadVersion:
			return sizeof(TWireLocalVersion);
		case EOpReadBufferSize:
			return sizeof(TWireBuffers);
		case EOpFeatures:
			return sizeof(TUint64);
		case EOpReadAddress:
			return sizeof(TWireAddress);
		case EOpReadAfh:
			return 13;
		default:
			return 0;
	}
}

void MHciObserver::Complete(TUint aOpcode, TInt aStatus, const TDesC8& aData) {
	if (!aStatus && aData.Length() < MinimumReply(aOpcode))
		aStatus = KInvalidParameters;
	const TUint8* data = aData.Ptr();
	TInt n = aData.Length();
	TUint byte = n ? data[0] : 0;
	TUint value = n >= 2 ? Word(data) : 0;
	switch (aOpcode) {
		case EOpInquiryCancel:
			return InquiryCancel(aStatus);
		case EOpPeriodicInquiry:
			return PeriodicInquiry(aStatus);
		case EOpExitPeriodicInquiry:
			return ExitPeriodicInquiry(aStatus);
		case EOpLinkKeyReply:
			return LinkKeyReply(aStatus);
		case EOpLinkKeyNegative:
			return LinkKeyNegative(aStatus);
		case EOpPinReply:
			return PinReply(aStatus);
		case EOpPinNegative:
			return PinNegative(aStatus);
		case EOpRole:
			return Role(aStatus, n >= 3 ? data[2] : 0, value);
		case EOpLinkPolicy:
			return LinkPolicy(aStatus, value);
		case EOpEventMask:
			return EventMask(aStatus);
		case EOpReset:
			return Reset(aStatus);
		case EOpEventFilter:
			return EventFilter(aStatus);
		case EOpFlushed:
			return Flushed(aStatus, value);
		case EOpCreateNewUnitKey:
			return CreateNewUnitKey(aStatus);
		case EOpReadKeys:
			return ReadKeys(aStatus, n >= 4 ? Word(data + 2) : 0, value);
		case EOpWriteKeys:
			return WriteKeys(aStatus, byte);
		case EOpDeleteKeys:
			return DeleteKeys(aStatus, value);
		case EOpWriteName:
			return WriteName(aStatus);
		case EOpReadName:
			return ReadName(aStatus, DeviceName(aData));
		case EOpReadAcceptTimeout:
			return ReadTimeout(aStatus, 0, value);
		case EOpAcceptTimeout:
			return AcceptTimeout(aStatus);
		case EOpReadPageTimeout:
			return ReadTimeout(aStatus, 1, value);
		case EOpPageTimeout:
			return PageTimeout(aStatus);
		case EOpReadScan:
			return ReadScan(aStatus, byte);
		case EOpWriteScan:
			return WriteScan(aStatus);
		case EOpReadAuthentication:
			return ReadAuthentication(aStatus, byte);
		case EOpWriteAuthentication:
			return WriteAuthentication(aStatus);
		case EOpReadEncryption:
			return ReadEncryption(aStatus, byte);
		case EOpWriteEncryption:
			return WriteEncryption(aStatus);
		case EOpReadClass:
			return ReadClass(aStatus, n >= 3 ? DeviceClass(data) : 0);
		case EOpWriteClass:
			return WriteClass(aStatus);
		case EOpReadVoice:
			return ReadVoice(aStatus, value);
		case EOpWriteVoice:
			return WriteVoice(aStatus);
		case EOpFlowControl:
			return FlowControl(aStatus);
		case EOpHostBufferSize:
			return HostBufferSize(aStatus);
		case EOpCompletedPackets:
			return CompletedPackets(aStatus);
		case EOpSupervision:
			return Supervision(aStatus);
		case EOpSupportedCodes:
			return SupportedCodes(aStatus, byte);
		case EOpReadInquiryCodes: {
			TUint codes[64];
			if (byte > 64 || n != 1 + 3 * TInt(byte))
				return InquiryCodes(aStatus ? aStatus : KInvalidParameters, 0, NULL);
			for (TUint i = 0; i < byte; ++i)
				codes[i] = DeviceClass(data + 1 + 3 * i);
			return InquiryCodes(aStatus, byte, codes);
		}
		case EOpWriteInquiryCodes:
			return WriteInquiryCodes(aStatus);
		case EOpSetAfh:
			return SetAfh(aStatus);
		case EOpReadAfhMode:
			return ReadAfhMode(aStatus, byte);
		case EOpWriteAfh:
			return WriteAfh(aStatus);
		case EOpReadVersion: {
			TLocalVersion version = {};
			if (!aStatus) {
				const TWireLocalVersion& info = *reinterpret_cast<const TWireLocalVersion*>(data);
				version.iVersion = info.iVersion;
				version.iRevision = info.iRevision;
				version.iLmp = LmpVersion(info.iLmp);
			}
			return Version(aStatus, version);
		}
		case EOpFeatures:
			return Features(aStatus, n >= 8 ? FeatureMask(data) : 0);
		case EOpReadBufferSize: {
			if (aStatus)
				return BufferSize(aStatus, 0, 0, 0, 0);
			const TWireBuffers& info = *reinterpret_cast<const TWireBuffers*>(data);
			return BufferSize(0, info.iAclSize, info.iScoSize, info.iAclCount, info.iScoCount);
		}
		case EOpCountry:
			return Country(aStatus, byte);
		case EOpReadAddress: {
			TDeviceAddress address = {};
			if (n >= 6)
				address = DeviceAddress(data);
			return Address(aStatus, address);
		}
		case EOpReadAfh:
			if (n >= 13)
				return ReadAfh(aStatus, value, data[2], aData.Mid(3));
			return ReadAfh(aStatus ? aStatus : KInvalidParameters, value, 0, KNullDesC8);
		default:
			return CommandError(aStatus, aOpcode);
	}
}

void MHciObserver::Event(TUint aCode, const TDesC8& aData) {
	const TUint8* p = aData.Ptr();
	TInt n = aData.Length();
	if (!n)
		return;
	TUint status = p[0];
	TUint handle = 0;
	if (n >= TInt(sizeof(TWireStatusHandle)))
		handle = reinterpret_cast<const TWireStatusHandle*>(p)->iHandle;
	switch (aCode) {
		case EEvInquiryComplete:
			return InquiryComplete(status, 0);
		case EEvInquiryResult:
			if (n != TInt(1 + sizeof(TWireInquiry) * p[0]))
				return;
			for (TInt i = 0; i < p[0]; ++i) {
				const TWireInquiry& entry = reinterpret_cast<const TWireInquiry*>(p + 1)[i];
				TInquiryResult result = { entry.iRepeat, entry.iPeriod, entry.iMode, entry.iOffset,
					DeviceAddress(entry.iAddress.iBytes), DeviceClass(entry.iClass.iBytes) };
				InquiryResult(0, result);
			}
			break;
		case EEvConnected: {
			if (n != sizeof(TWireConnection))
				return HardwareError(KInvalidParameters);
			const TWireConnection& event = *reinterpret_cast<const TWireConnection*>(p);
			TConnection connection = { event.iHandle, DeviceAddress(event.iAddress.iBytes), 0,
				event.iType, event.iEncryption };
			return Connected(event.iStatus, connection);
		}
		case EEvConnectionRequest: {
			if (n != sizeof(TWireRequest))
				return;
			const TWireRequest& event = *reinterpret_cast<const TWireRequest*>(p);
			TConnection connection = { 0, DeviceAddress(event.iAddress.iBytes),
				DeviceClass(event.iClass.iBytes), event.iType, 0 };
			return ConnectionRequest(connection);
		}
		case EEvDisconnected:
			if (n == 4)
				Disconnected(status, handle, p[3]);
			break;
		case EEvAuthenticated:
			return Authenticated(n == 3 ? status : KInvalidParameters, n == 3 ? handle : KUnknownHandle);
		case EEvRemoteName:
			if (n >= 7)
				RemoteName(status, DeviceAddress(p + 1), DeviceName(aData.Mid(7)));
			break;
		case EEvEncryption:
			if (n == 4)
				Encryption(status, handle, p[3]);
			break;
		case EEvLinkKeyChanged:
			return LinkKeyChanged(n == 3 ? status : KInvalidParameters, n == 3 ? handle : KUnknownHandle);
		case EEvMasterKey:
			if (n == 4)
				MasterKey(status, handle, p[3]);
			break;
		case EEvRemoteFeatures:
			if (n == 11)
				RemoteFeatures(status, handle, FeatureMask(p + 3));
			break;
		case EEvRemoteVersion:
			if (n == 8)
				RemoteVersion(status, handle, LmpVersion(*reinterpret_cast<const TWireVersion*>(p + 3)));
			break;
		case EEvCommandComplete: {
			if (n < 3)
				return HardwareError(KInvalidParameters);
			if (n == 3) {
				Credits(p[0]);
				if (handle)
					Complete(handle, KInvalidParameters, KNullDesC8);
				return;
			}
			const TCommandComplete& reply = *reinterpret_cast<const TCommandComplete*>(p);
			Credits(reply.iCredits);
			return Complete(reply.iOpcode, reply.iStatus, aData.Mid(sizeof(reply)));
		}
		case EEvCommandStatus: {
			if (n != sizeof(TCommandStatus))
				return HardwareError(KInvalidParameters);
			const TCommandStatus& reply = *reinterpret_cast<const TCommandStatus*>(p);
			Credits(reply.iCredits);
			if (reply.iStatus)
				return Rejected(reply.iOpcode, reply.iStatus);
			return CommandAccepted(reply.iOpcode);
		}
		case EEvHardwareError:
			return HardwareError(p[0]);
		case EEvFlush:
			if (n == 2)
				Flush(Word(p));
			break;
		case EEvRoleChange:
			if (n == sizeof(TWireRoleChange)) {
				const TWireRoleChange& event = *reinterpret_cast<const TWireRoleChange*>(p);
				RoleChange(event.iStatus, DeviceAddress(event.iAddress.iBytes), event.iRole);
			}
			break;
		case EEvCompleted:
			if (n != TInt(1 + sizeof(TWireCompleted) * p[0]))
				return;
			for (TInt i = 0; i < p[0]; ++i) {
				const TWireCompleted& entry = reinterpret_cast<const TWireCompleted*>(p + 1)[i];
				Completed(entry.iHandle, entry.iCount);
			}
			break;
		case EEvModeChange:
			if (n == sizeof(TWireModeChange)) {
				const TWireModeChange& event = *reinterpret_cast<const TWireModeChange*>(p);
				ModeChange(event.iLink.iStatus, event.iLink.iHandle, event.iMode, event.iInterval);
			}
			break;
		case EEvPinRequest:
			if (n == 6)
				PinRequest(DeviceAddress(p));
			break;
		case EEvKeyRequest:
			if (n == 6)
				KeyRequest(DeviceAddress(p));
			break;
		case EEvKeyNotification: {
			if (n != sizeof(TWireKey))
				return;
			const TWireKey& event = *reinterpret_cast<const TWireKey*>(p);
			TBuf8<16> key;
			for (TInt i = sizeof(event.iKey); i > 0; --i)
				key.Append(event.iKey[i - 1]);
			return KeyNotification(DeviceAddress(event.iAddress.iBytes), key);
		}
		case EEvOverflow:
			return Overflow(p[0]);
		case EEvMaxSlots:
			if (n == 3)
				MaxSlots(Word(p), p[2]);
			break;
		case EEvClockOffset:
			if (n == 5)
				ClockOffset(status, handle, Word(p + 3));
			break;
		case EEvPacketType:
			if (n == 5)
				PacketType(status, handle, Word(p + 3));
			break;
		case EEvQosViolation:
			if (n == 2)
				QosViolation(Word(p));
			break;
		case EEvPageMode:
			if (n == 7)
				PageMode(DeviceAddress(p), p[6]);
			break;
		case EEvPageRepeat:
			if (n == 7)
				PageRepeat(DeviceAddress(p), p[6]);
			break;
		case EEvSyncConnected: {
			if (n != sizeof(TWireSync))
				return;
			const TWireSync& event = *reinterpret_cast<const TWireSync*>(p);
			return SyncConnected(event.iStatus, event.iHandle, DeviceAddress(event.iAddress.iBytes),
				event.iType, event.iInterval, event.iWindow, event.iRx, event.iTx, event.iAirMode);
		}
		case EEvSyncChanged: {
			if (n != sizeof(TWireSyncChange))
				return;
			const TWireSyncChange& event = *reinterpret_cast<const TWireSyncChange*>(p);
			return SyncChanged(event.iStatus, event.iHandle, event.iInterval, event.iWindow, event.iRx, event.iTx);
		}
		case EEvVendor:
			return Vendor(TPtrC8(aData));
	}
}
