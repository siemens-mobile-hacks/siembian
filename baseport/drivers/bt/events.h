#ifndef SIMBA_HCI_EVENTS_H
#define SIMBA_HCI_EVENTS_H

#include "frames.h"

struct TInquiryResult {
	TUint8 iRepeat;
	TUint8 iPeriod;
	TUint8 iMode;
	TUint16 iOffset;
	TDeviceAddress iAddress;
	TUint iClass;
};

struct TConnection {
	TUint16 iHandle;
	TDeviceAddress iAddress;
	TUint iClass;
	TUint iType;
	TUint iEncryption;
};

struct TVersionInfo {
	TUint8 iVersion;
	TUint16 iManufacturer;
	TUint16 iSubversion;
};

struct TLocalVersion {
	TUint8 iVersion;
	TUint16 iRevision;
	TVersionInfo iLmp;
};

__ASSERT_COMPILE(sizeof(TConnection) == 24);
__ASSERT_COMPILE(sizeof(TInquiryResult) == 20);

class MHciObserver {
public:
	virtual void Credits(TUint) = 0;
	virtual void Reserved() = 0;
	virtual void Channels(TUint) = 0;
	virtual void InquiryComplete(TInt, TInt) = 0;
	virtual void InquiryResult(TInt, const TInquiryResult&) = 0;
	virtual void Connected(TInt, const TConnection&) = 0;
	virtual void ConnectionRequest(const TConnection&) = 0;
	virtual void Disconnected(TInt, TUint, TUint) = 0;
	virtual void Authenticated(TInt, TUint) = 0;
	virtual void RemoteName(TInt, const TDeviceAddress&, const TDesC8&) = 0;
	virtual void Encryption(TInt, TUint, TUint) = 0;
	virtual void LinkKeyChanged(TInt, TUint) = 0;
	virtual void MasterKey(TInt, TUint, TUint) = 0;
	virtual void RemoteFeatures(TInt, TUint, TUint64) = 0;
	virtual void RemoteVersion(TInt, TUint, const TVersionInfo&) = 0;
	virtual void QosSetup() = 0;
	virtual void CommandError(TInt, TUint) = 0;
	virtual void CommandAccepted(TUint) = 0;
	virtual void HardwareError(TUint) = 0;
	virtual void Flush(TUint) = 0;
	virtual void RoleChange(TInt, const TDeviceAddress&, TUint) = 0;
	virtual void Completed(TUint, TUint) = 0;
	virtual void ModeChange(TInt, TUint, TUint, TUint) = 0;
	virtual void ReturnKeys() = 0;
	virtual void PinRequest(const TDeviceAddress&) = 0;
	virtual void KeyRequest(const TDeviceAddress&) = 0;
	virtual void KeyNotification(const TDeviceAddress&, const TDesC8&) = 0;
	virtual void Loopback() = 0;
	virtual void Overflow(TUint) = 0;
	virtual void MaxSlots(TUint, TUint) = 0;
	virtual void ClockOffset(TInt, TUint, TUint) = 0;
	virtual void PacketType(TInt, TUint, TUint) = 0;
	virtual void QosViolation(TUint) = 0;
	virtual void PageMode(const TDeviceAddress&, TUint) = 0;
	virtual void PageRepeat(const TDeviceAddress&, TUint) = 0;
	virtual void Acl(TUint, TUint, const TDesC8&) = 0;
	virtual void Sco(TUint, const TDesC8&) = 0;
	virtual void Reset(TInt) = 0;
	virtual void Supervision(TInt) = 0;
	virtual void LinkKeyReply(TInt) = 0;
	virtual void LinkKeyNegative(TInt) = 0;
	virtual void PinReply(TInt) = 0;
	virtual void PinNegative(TInt) = 0;
	virtual void InquiryCancel(TInt) = 0;
	virtual void PeriodicInquiry(TInt) = 0;
	virtual void ExitPeriodicInquiry(TInt) = 0;
	virtual void EventMask(TInt) = 0;
	virtual void EventFilter(TInt) = 0;
	virtual void CreateNewUnitKey(TInt) = 0;
	virtual void WriteName(TInt) = 0;
	virtual void WriteAuthentication(TInt) = 0;
	virtual void WriteEncryption(TInt) = 0;
	virtual void PageTimeout(TInt) = 0;
	virtual void AcceptTimeout(TInt) = 0;
	virtual void WriteClass(TInt) = 0;
	virtual void WriteVoice(TInt) = 0;
	virtual void WriteInquiryCodes(TInt) = 0;
	virtual void FlowControl(TInt) = 0;
	virtual void HostBufferSize(TInt) = 0;
	virtual void CompletedPackets(TInt) = 0;
	virtual void WriteScan(TInt) = 0;
	virtual void LinkPolicy(TInt, TUint) = 0;
	virtual void ReadKeys(TInt, TUint, TUint) = 0;
	virtual void WriteKeys(TInt, TUint) = 0;
	virtual void DeleteKeys(TInt, TUint) = 0;
	virtual void ReadScan(TInt, TUint) = 0;
	virtual void ReadAuthentication(TInt, TUint) = 0;
	virtual void ReadEncryption(TInt, TUint) = 0;
	virtual void Address(TInt, const TDeviceAddress&) = 0;
	virtual void ReadClass(TInt, TUint) = 0;
	virtual void ReadVoice(TInt, TUint) = 0;
	virtual void ReadName(TInt, const TDesC8&) = 0;
	virtual void ReadTimeout(TInt, TUint, TUint) = 0;
	virtual void Version(TInt, TLocalVersion) = 0;
	virtual void Features(TInt, TUint64) = 0;
	virtual void Country(TInt, TUint) = 0;
	virtual void SupportedCodes(TInt, TUint) = 0;
	virtual void InquiryCodes(TInt, TUint, const TUint*) = 0;
	virtual void BufferSize(TInt, TUint, TUint, TUint, TUint) = 0;
	virtual void Role(TInt, TUint, TUint) = 0;
	virtual void Vendor(TPtrC8) = 0;
	virtual void Power(TInt) = 0;
	virtual void SetAfh(TInt) = 0;
	virtual void ReadAfh(TInt, TUint, TUint, const TDesC8&) = 0;
	virtual void WriteAfh(TInt) = 0;
	virtual void ReadAfhMode(TInt, TUint) = 0;
	virtual void Flushed(TInt, TUint) = 0;
	virtual void SyncConnected(TInt, TUint, const TDeviceAddress&, TUint, TUint, TUint, TUint, TUint, TUint) = 0;
	virtual void SyncChanged(TInt, TUint, TUint, TUint, TUint, TUint) = 0;
	virtual void SyncError() = 0;

	void Event(TUint aCode, const TDesC8& aData);
	void Rejected(TUint aOpcode, TInt aStatus);
	void Complete(TUint aOpcode, TInt aStatus, const TDesC8& aData);
};

#endif
