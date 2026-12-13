#ifndef SIMBA_HCI_FRAMES_H
#define SIMBA_HCI_FRAMES_H

#include <e32base.h>

enum TH4Type { ECommand = 1, EAcl, ESco, EEvent };

struct TDeviceAddress {
	TUint8 iBytes[6];
	TUint8 iReserved[2];
};

class CCommand : public CBase {
public:
	CCommand(TUint aOpcode);
	void Byte(TUint aValue);
	void Put(TUint aValue, TInt aBytes);
	void Reverse(const TUint8* aData, TInt aLength);
	void Address(const TDeviceAddress& aAddress);

	TBuf8<259> iPacket;
};

class CDataFrame : public CBase {
public:
	static CDataFrame* NewL(TH4Type aType, TInt aSize);
	~CDataFrame();
	void Set(TUint aHandle, TUint aFlags, const TDesC8& aPayload);

	RBuf8 iPacket;
};

struct TEventFilter {
	TUint iType;
	TUint iCondition;
	TUint iClass;
	TUint iMask;
	TDeviceAddress iAddress;
	TUint8 iAccept;
};

__ASSERT_COMPILE(_FOFF(TEventFilter, iAccept) == 24);

class CCommands : public CBase {
public:
	virtual TInt Send(CCommand& aCommand) = 0;
	virtual TInt SendVendorCommand();
	virtual TInt SendVendorData();
	virtual void FormatAcl(CDataFrame& aFrame, TUint aHandle, TUint aFlags, const TDesC8& aData);
	virtual void FormatSco(CDataFrame& aFrame, TUint aHandle, const TDesC8& aData);
	virtual TInt SendAcl(const CDataFrame& aFrame) = 0;
	virtual TInt SendSco(const CDataFrame& aFrame) = 0;
	virtual TUint Handle(const CDataFrame& aFrame);
	virtual TUint Opcode(const CCommand& aCommand);
	virtual void Inquiry(CCommand& aCmd, TUint aLap, TUint aLength, TUint aCount);
	virtual void InquiryCancel(CCommand&);
	virtual void PeriodicInquiry(CCommand& aCmd, TUint aMax, TUint aMin, TUint aLap, TUint aLength, TUint aCount);
	virtual void ExitPeriodicInquiry(CCommand&);
	virtual void CreateConnection(
		CCommand& aCmd,
		const TDeviceAddress& aAddress,
		TUint aType,
		TUint aRepeat,
		TUint aMode,
		TUint aOffset,
		TUint aRole
	);
	virtual void AddSco(CCommand& aCmd, TUint aHandle, TUint aType);
	virtual void SetupSync(
		CCommand& aCmd,
		TUint aHandle,
		TUint aTx,
		TUint aRx,
		TUint aLatency,
		TUint aVoice,
		TUint aRetransmit,
		TUint aTypes
	);
	virtual void AcceptSync(
		CCommand& aCmd,
		const TDeviceAddress& aAddress,
		TUint aTx,
		TUint aRx,
		TUint aLatency,
		TUint aVoice,
		TUint aRetransmit,
		TUint aTypes
	);
	virtual void RejectSync(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aReason);
	virtual void AcceptConnection(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aRole);
	virtual void RejectConnection(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aReason);
	virtual void LinkKeyReply(CCommand& aCmd, const TDeviceAddress& aAddress, const TDesC8& aKey);
	virtual void LinkKeyNegative(CCommand& aCmd, const TDeviceAddress& aAddress);
	virtual void PinReply(CCommand& aCmd, const TDeviceAddress& aAddress, const TDesC8& aPin);
	virtual void PinNegative(CCommand& aCmd, const TDeviceAddress& aAddress);
	virtual void Disconnect(CCommand& aCmd, TUint aHandle, TUint aReason);
	virtual void ChangePacketType(CCommand& aCmd, TUint aHandle, TUint aTypes);
	virtual void Authenticate(CCommand& aCmd, TUint aHandle);
	virtual void Encrypt(CCommand& aCmd, TUint aHandle, TUint aEnable);
	virtual void ChangeLinkKey(CCommand& aCmd, TUint aHandle);
	virtual void MasterLinkKey(CCommand& aCmd, TUint aFlag);
	virtual void RemoteFeatures(CCommand& aCmd, TUint aHandle);
	virtual void RemoteVersion(CCommand& aCmd, TUint aHandle);
	virtual void RemoteName(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aRepeat, TUint aMode, TUint aOffset);
	virtual void ReadClockOffset(CCommand& aCmd, TUint aHandle);
	virtual void WriteLinkPolicy(CCommand& aCmd, TUint aHandle, TUint aPolicy);
	virtual void Hold(CCommand& aCmd, TUint aHandle, TUint aMax, TUint aMin);
	virtual void Sniff(CCommand& aCmd, TUint aHandle);
	virtual void ExitSniff(CCommand& aCmd, TUint aHandle);
	virtual void Park(CCommand& aCmd, TUint aHandle, TUint aMax, TUint aMin);
	virtual void ExitPark(CCommand& aCmd, TUint aHandle);
	virtual void DiscoverRole(CCommand& aCmd, TUint aHandle);
	virtual void SwitchRole(CCommand& aCmd, TUint aRole, const TDeviceAddress& aAddress);
	virtual void SetEventMask(CCommand& aCmd, const TUint32* aMask);
	virtual void Reset(CCommand&);
	virtual void SetEventFilter(CCommand& aCmd, const TEventFilter& aFilter);
	virtual void Flush(CCommand& aCmd, TUint aHandle);
	virtual void CreateNewUnitKey(CCommand&);
	virtual void ReadStoredKey(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aAll);
	virtual void WriteStoredKey(CCommand& aCmd, const TDeviceAddress& aAddress, const TDesC8& aKey);
	virtual void DeleteStoredKey(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aAll);
	virtual void WriteName(CCommand& aCmd, const TDesC8& aName);
	virtual void ReadName(CCommand&);
	virtual void ReadAcceptTimeout(CCommand&);
	virtual void WriteAcceptTimeout(CCommand& aCmd, TUint aTimeout);
	virtual void ReadPageTimeout(CCommand&);
	virtual void WritePageTimeout(CCommand& aCmd, TUint aTimeout);
	virtual void ReadScanEnable(CCommand&);
	virtual void WriteScanEnable(CCommand& aCmd, TUint aMode);
	virtual void ReadInquiryCodes(CCommand&);
	virtual void WriteInquiryCodes(CCommand& aCmd, TInt aCount, const TUint* aCodes);
	virtual void ReadSupportedCodes(CCommand&);
	virtual void ReadAuthentication(CCommand&);
	virtual void WriteAuthentication(CCommand& aCmd, TUint aMode);
	virtual void ReadEncryption(CCommand&);
	virtual void WriteEncryption(CCommand& aCmd, TUint aMode);
	virtual void ReadClass(CCommand&);
	virtual void WriteClass(CCommand& aCmd, TUint aClass);
	virtual void ReadVoice(CCommand&);
	virtual void WriteVoice(CCommand& aCmd, TUint aVoice);
	virtual void ReadVersion(CCommand&);
	virtual void ReadFeatures(CCommand&);
	virtual void ReadBufferSize(CCommand&);
	virtual void ReadCountry(CCommand&);
	virtual void ReadAddress(CCommand&);
	virtual void SetFlowControl(CCommand& aCmd, TUint aMode);
	virtual void CompletedPackets(CCommand& aCmd, TInt aCount, const TUint16* aHandles, const TUint16* aCounts);
	virtual void HostBufferSize(CCommand& aCmd, TUint aAcl, TUint aSco, TUint aAclCount, TUint aScoCount);
	virtual void WriteSupervisionTimeout(CCommand& aCmd, TUint aHandle, TUint aTimeout);
	virtual void Vendor(CCommand& aCmd, const TDesC8& aPacket);
	virtual void Reserved();
	virtual TInt AclOverhead();
	virtual TInt ScoOverhead();
	virtual void SetAfh(CCommand& aCmd, const TDesC8& aMap);
	virtual void ReadAfh(CCommand& aCmd, TUint aHandle);
	virtual void WriteAfh(CCommand& aCmd, TBool aEnable);
	virtual void ReadAfhMode(CCommand&);

private:
	static void SyncParams(
		CCommand& aCmd,
		TUint aTx,
		TUint aRx,
		TUint aLatency,
		TUint aVoice,
		TUint aRetransmit,
		TUint aTypes
	);
};

#endif
