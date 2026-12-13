#include "events.h"

class TObserver : public MHciObserver {
public:
	TInt iStatus;
	TInt iCallback;
	TUint iCredits;
	TUint iChannels;
	TInt iPower;
	TInt iStarts;
	TBool iWaiting;
	TBool iInjectError;
	TBool iFailed;
	TLocalVersion iVersion;
	TUint iHandle;
	TUint iFlags;
	TBuf8<8> iAcl;
	TBuf8<8> iVendor;

	void Credits(TUint aCredits) {
		iCredits = aCredits;
	}

	void Reserved() {
		User::Panic(_L("Unexpected HCI"), 1);
	}

	void Channels(TUint aChannels) {
		iChannels = aChannels;
	}

	void InquiryComplete(TInt, TInt) {
		User::Panic(_L("Unexpected HCI"), 3);
	}

	void InquiryResult(TInt, const TInquiryResult&) {
		User::Panic(_L("Unexpected HCI"), 4);
	}

	void Connected(TInt aStatus, const TConnection&) {
		iCallback = 5;
		iStatus = aStatus;
	}

	void ConnectionRequest(const TConnection&) {
		User::Panic(_L("Unexpected HCI"), 6);
	}

	void Disconnected(TInt aStatus, TUint, TUint) {
		iCallback = 7;
		iStatus = aStatus;
	}

	void Authenticated(TInt aStatus, TUint) {
		iCallback = 8;
		iStatus = aStatus;
	}

	void RemoteName(TInt aStatus, const TDeviceAddress&, const TDesC8&) {
		iCallback = 9;
		iStatus = aStatus;
	}

	void Encryption(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 10);
	}

	void LinkKeyChanged(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 11);
	}

	void MasterKey(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 12);
	}

	void RemoteFeatures(TInt aStatus, TUint, TUint64) {
		iCallback = 13;
		iStatus = aStatus;
	}

	void RemoteVersion(TInt, TUint, const TVersionInfo&) {
		User::Panic(_L("Unexpected HCI"), 14);
	}

	void QosSetup() {
		User::Panic(_L("Unexpected HCI"), 15);
	}

	void CommandError(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 16);
	}

	void CommandAccepted(TUint) {
		User::Panic(_L("Unexpected HCI"), 17);
	}

	void HardwareError(TUint) {
		iFailed = ETrue;
		CActiveScheduler::Stop();
	}

	void Flush(TUint) {
		User::Panic(_L("Unexpected HCI"), 19);
	}

	void RoleChange(TInt, const TDeviceAddress&, TUint) {
		User::Panic(_L("Unexpected HCI"), 20);
	}

	void Completed(TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 21);
	}

	void ModeChange(TInt, TUint, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 22);
	}

	void ReturnKeys() {
		User::Panic(_L("Unexpected HCI"), 23);
	}

	void PinRequest(const TDeviceAddress&) {
		User::Panic(_L("Unexpected HCI"), 24);
	}

	void KeyRequest(const TDeviceAddress&) {
		User::Panic(_L("Unexpected HCI"), 25);
	}

	void KeyNotification(const TDeviceAddress&, const TDesC8&) {
		User::Panic(_L("Unexpected HCI"), 26);
	}

	void Loopback() {
		User::Panic(_L("Unexpected HCI"), 27);
	}

	void Overflow(TUint) {
		User::Panic(_L("Unexpected HCI"), 28);
	}

	void MaxSlots(TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 29);
	}

	void ClockOffset(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 30);
	}

	void PacketType(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 31);
	}

	void QosViolation(TUint) {
		User::Panic(_L("Unexpected HCI"), 32);
	}

	void PageMode(const TDeviceAddress&, TUint) {
		User::Panic(_L("Unexpected HCI"), 33);
	}

	void PageRepeat(const TDeviceAddress&, TUint) {
		User::Panic(_L("Unexpected HCI"), 34);
	}

	void Acl(TUint aHandle, TUint aFlags, const TDesC8& aData) {
		iHandle = aHandle;
		iFlags = aFlags;
		iAcl.Copy(aData);
	}

	void Sco(TUint, const TDesC8&) {
		User::Panic(_L("Unexpected HCI"), 36);
	}

	void Reset(TInt) {
		User::Panic(_L("Unexpected HCI"), 37);
	}

	void Supervision(TInt) {
		User::Panic(_L("Unexpected HCI"), 38);
	}

	void LinkKeyReply(TInt) {
		User::Panic(_L("Unexpected HCI"), 39);
	}

	void LinkKeyNegative(TInt) {
		User::Panic(_L("Unexpected HCI"), 40);
	}

	void PinReply(TInt) {
		User::Panic(_L("Unexpected HCI"), 41);
	}

	void PinNegative(TInt) {
		User::Panic(_L("Unexpected HCI"), 42);
	}

	void InquiryCancel(TInt) {
		User::Panic(_L("Unexpected HCI"), 43);
	}

	void PeriodicInquiry(TInt) {
		User::Panic(_L("Unexpected HCI"), 44);
	}

	void ExitPeriodicInquiry(TInt) {
		User::Panic(_L("Unexpected HCI"), 45);
	}

	void EventMask(TInt) {
		User::Panic(_L("Unexpected HCI"), 46);
	}

	void EventFilter(TInt) {
		User::Panic(_L("Unexpected HCI"), 47);
	}

	void CreateNewUnitKey(TInt aStatus) {
		iCallback = 48;
		iStatus = aStatus;
	}

	void WriteName(TInt) {
		User::Panic(_L("Unexpected HCI"), 49);
	}

	void WriteAuthentication(TInt) {
		User::Panic(_L("Unexpected HCI"), 50);
	}

	void WriteEncryption(TInt) {
		User::Panic(_L("Unexpected HCI"), 51);
	}

	void PageTimeout(TInt) {
		User::Panic(_L("Unexpected HCI"), 52);
	}

	void AcceptTimeout(TInt) {
		User::Panic(_L("Unexpected HCI"), 53);
	}

	void WriteClass(TInt) {
		User::Panic(_L("Unexpected HCI"), 54);
	}

	void WriteVoice(TInt) {
		User::Panic(_L("Unexpected HCI"), 55);
	}

	void WriteInquiryCodes(TInt) {
		User::Panic(_L("Unexpected HCI"), 56);
	}

	void FlowControl(TInt) {
		User::Panic(_L("Unexpected HCI"), 57);
	}

	void HostBufferSize(TInt) {
		User::Panic(_L("Unexpected HCI"), 58);
	}

	void CompletedPackets(TInt) {
		User::Panic(_L("Unexpected HCI"), 59);
	}

	void WriteScan(TInt) {
		User::Panic(_L("Unexpected HCI"), 60);
	}

	void LinkPolicy(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 61);
	}

	void ReadKeys(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 62);
	}

	void WriteKeys(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 63);
	}

	void DeleteKeys(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 64);
	}

	void ReadScan(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 65);
	}

	void ReadAuthentication(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 66);
	}

	void ReadEncryption(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 67);
	}

	void Address(TInt aStatus, const TDeviceAddress&) {
		iCallback = 68;
		iStatus = aStatus;
	}

	void ReadClass(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 69);
	}

	void ReadVoice(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 70);
	}

	void ReadName(TInt, const TDesC8&) {
		User::Panic(_L("Unexpected HCI"), 71);
	}

	void ReadTimeout(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 72);
	}

	void Version(TInt aStatus, TLocalVersion aVersion) {
		if (iInjectError)
			User::Leave(KErrCorrupt);
		iVersion = aVersion;
		iCallback = 73;
		iStatus = aStatus;
		if (iWaiting)
			CActiveScheduler::Stop();
	}

	void Features(TInt aStatus, TUint64) {
		iCallback = 74;
		iStatus = aStatus;
	}

	void Country(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 75);
	}

	void SupportedCodes(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 76);
	}

	void InquiryCodes(TInt, TUint, const TUint*) {
		User::Panic(_L("Unexpected HCI"), 77);
	}

	void BufferSize(TInt, TUint, TUint, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 78);
	}

	void Role(TInt, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 79);
	}

	void Vendor(TPtrC8 aData) {
		iVendor.Copy(aData);
	}

	void Power(TInt aPower) {
		iPower = aPower;
		if (aPower == 0)
			++iStarts;
	}

	void SetAfh(TInt) {
		User::Panic(_L("Unexpected HCI"), 82);
	}

	void ReadAfh(TInt, TUint, TUint, const TDesC8&) {
		User::Panic(_L("Unexpected HCI"), 83);
	}

	void WriteAfh(TInt) {
		User::Panic(_L("Unexpected HCI"), 84);
	}

	void ReadAfhMode(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 85);
	}

	void Flushed(TInt, TUint) {
		User::Panic(_L("Unexpected HCI"), 86);
	}

	void SyncConnected(TInt, TUint, const TDeviceAddress&, TUint, TUint, TUint, TUint, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 87);
	}

	void SyncChanged(TInt, TUint, TUint, TUint, TUint, TUint) {
		User::Panic(_L("Unexpected HCI"), 88);
	}

	void SyncError() {
		User::Panic(_L("Unexpected HCI"), 89);
	}
};
