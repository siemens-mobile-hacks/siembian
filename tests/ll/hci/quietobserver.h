#ifndef __QUIETOBSERVER_H__
#define __QUIETOBSERVER_H__

#include "events.h"

// Ignores every event, so that a test handles only its own ones.
class TQuietObserver : public MHciObserver {
public:
	void Credits(TUint) {
	}
	void Reserved() {
	}
	void Channels(TUint) {
	}
	void InquiryComplete(TInt, TInt) {
	}
	void InquiryResult(TInt, const TInquiryResult&) {
	}
	void Connected(TInt, const TConnection&) {
	}
	void ConnectionRequest(const TConnection&) {
	}
	void Disconnected(TInt, TUint, TUint) {
	}
	void Authenticated(TInt, TUint) {
	}
	void RemoteName(TInt, const TDeviceAddress&, const TDesC8&) {
	}
	void Encryption(TInt, TUint, TUint) {
	}
	void LinkKeyChanged(TInt, TUint) {
	}
	void MasterKey(TInt, TUint, TUint) {
	}
	void RemoteFeatures(TInt, TUint, TUint64) {
	}
	void RemoteVersion(TInt, TUint, const TVersionInfo&) {
	}
	void QosSetup() {
	}
	void CommandError(TInt, TUint) {
	}
	void CommandAccepted(TUint) {
	}
	void HardwareError(TUint) {
	}
	void Flush(TUint) {
	}
	void RoleChange(TInt, const TDeviceAddress&, TUint) {
	}
	void Completed(TUint, TUint) {
	}
	void ModeChange(TInt, TUint, TUint, TUint) {
	}
	void ReturnKeys() {
	}
	void PinRequest(const TDeviceAddress&) {
	}
	void KeyRequest(const TDeviceAddress&) {
	}
	void KeyNotification(const TDeviceAddress&, const TDesC8&) {
	}
	void Loopback() {
	}
	void Overflow(TUint) {
	}
	void MaxSlots(TUint, TUint) {
	}
	void ClockOffset(TInt, TUint, TUint) {
	}
	void PacketType(TInt, TUint, TUint) {
	}
	void QosViolation(TUint) {
	}
	void PageMode(const TDeviceAddress&, TUint) {
	}
	void PageRepeat(const TDeviceAddress&, TUint) {
	}
	void Acl(TUint, TUint, const TDesC8&) {
	}
	void Sco(TUint, const TDesC8&) {
	}
	void Reset(TInt) {
	}
	void Supervision(TInt) {
	}
	void LinkKeyReply(TInt) {
	}
	void LinkKeyNegative(TInt) {
	}
	void PinReply(TInt) {
	}
	void PinNegative(TInt) {
	}
	void InquiryCancel(TInt) {
	}
	void PeriodicInquiry(TInt) {
	}
	void ExitPeriodicInquiry(TInt) {
	}
	void EventMask(TInt) {
	}
	void EventFilter(TInt) {
	}
	void CreateNewUnitKey(TInt) {
	}
	void WriteName(TInt) {
	}
	void WriteAuthentication(TInt) {
	}
	void WriteEncryption(TInt) {
	}
	void PageTimeout(TInt) {
	}
	void AcceptTimeout(TInt) {
	}
	void WriteClass(TInt) {
	}
	void WriteVoice(TInt) {
	}
	void WriteInquiryCodes(TInt) {
	}
	void FlowControl(TInt) {
	}
	void HostBufferSize(TInt) {
	}
	void CompletedPackets(TInt) {
	}
	void WriteScan(TInt) {
	}
	void LinkPolicy(TInt, TUint) {
	}
	void ReadKeys(TInt, TUint, TUint) {
	}
	void WriteKeys(TInt, TUint) {
	}
	void DeleteKeys(TInt, TUint) {
	}
	void ReadScan(TInt, TUint) {
	}
	void ReadAuthentication(TInt, TUint) {
	}
	void ReadEncryption(TInt, TUint) {
	}
	void Address(TInt, const TDeviceAddress&) {
	}
	void ReadClass(TInt, TUint) {
	}
	void ReadVoice(TInt, TUint) {
	}
	void ReadName(TInt, const TDesC8&) {
	}
	void ReadTimeout(TInt, TUint, TUint) {
	}
	void Version(TInt, TLocalVersion) {
	}
	void Features(TInt, TUint64) {
	}
	void Country(TInt, TUint) {
	}
	void SupportedCodes(TInt, TUint) {
	}
	void InquiryCodes(TInt, TUint, const TUint*) {
	}
	void BufferSize(TInt, TUint, TUint, TUint, TUint) {
	}
	void Role(TInt, TUint, TUint) {
	}
	void Vendor(TPtrC8) {
	}
	void Power(TInt) {
	}
	void SetAfh(TInt) {
	}
	void ReadAfh(TInt, TUint, TUint, const TDesC8&) {
	}
	void WriteAfh(TInt) {
	}
	void ReadAfhMode(TInt, TUint) {
	}
	void Flushed(TInt, TUint) {
	}
	void SyncConnected(TInt, TUint, const TDeviceAddress&, TUint, TUint, TUint, TUint, TUint, TUint) {
	}
	void SyncChanged(TInt, TUint, TUint, TUint, TUint, TUint) {
	}
	void SyncError() {
	}
};

#endif
