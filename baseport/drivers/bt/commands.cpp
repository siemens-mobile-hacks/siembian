#include "frames.h"
#include "wire.h"

CCommand::CCommand(TUint aOpcode) {
	TCommandHeader header = { ECommand, TUint16(aOpcode), 0 };
	iPacket.Append(TPckgC<TCommandHeader>(header));
}

void CCommand::Byte(TUint aValue) {
	iPacket.Append(TUint8(aValue));
}

void CCommand::Put(TUint aValue, TInt aBytes) {
	while (aBytes--) {
		Byte(aValue);
		aValue >>= 8;
	}
}

void CCommand::Reverse(const TUint8* aData, TInt aLength) {
	while (aLength)
		Byte(aData[--aLength]);
}

void CCommand::Address(const TDeviceAddress& aAddress) {
	Reverse(aAddress.iBytes, 6);
}

CDataFrame* CDataFrame::NewL(TH4Type aType, TInt aSize) {
	TInt header = 1 + (aType == EAcl ? sizeof(TAclHeader) : sizeof(TScoHeader));
	if (aSize < 0 || aSize > (aType == EAcl ? 65535 : 255))
		User::Leave(KErrArgument);
	CDataFrame* self = new(ELeave) CDataFrame;
	CleanupStack::PushL(self);
	self->iPacket.CreateL(header + aSize);
	self->iPacket.Append(aType);
	CleanupStack::Pop(self);
	return self;
}

CDataFrame::~CDataFrame() {
	iPacket.Close();
}

void CDataFrame::Set(TUint aHandle, TUint aFlags, const TDesC8& aPayload) {
	iPacket.SetLength(1);
	if (iPacket[0] == EAcl) {
		TAclHeader header = { TUint16(aHandle | (aFlags << 12)), TUint16(aPayload.Length()) };
		iPacket.Append(TPckgC<TAclHeader>(header));
	} else {
		TScoHeader header = { TUint16(aHandle), TUint8(aPayload.Length()) };
		iPacket.Append(TPckgC<TScoHeader>(header));
	}
	iPacket.Append(aPayload);
}

TInt CCommands::SendVendorCommand() {
	return KErrNotSupported;
}

TInt CCommands::SendVendorData() {
	return KErrNotSupported;
}

void CCommands::FormatAcl(CDataFrame& aFrame, TUint aHandle, TUint aFlags, const TDesC8& aData) {
	aFrame.Set(aHandle, aFlags, aData);
}

void CCommands::FormatSco(CDataFrame& aFrame, TUint aHandle, const TDesC8& aData) {
	aFrame.Set(aHandle, 0, aData);
}

TUint CCommands::Handle(const CDataFrame& aFrame) {
	return reinterpret_cast<const TDataHeader*>(aFrame.iPacket.Ptr() + 1)->iHandleFlags & 0x0fff;
}

TUint CCommands::Opcode(const CCommand& aCommand) {
	return reinterpret_cast<const TCommandHeader*>(aCommand.iPacket.Ptr())->iOpcode;
}

void CCommands::Inquiry(CCommand& aCmd, TUint aLap, TUint aLength, TUint aCount) {
	aCmd.Put(aLap, 3);
	aCmd.Byte(aLength);
	aCmd.Byte(aCount);
}

void CCommands::InquiryCancel(CCommand&) {
}

void CCommands::PeriodicInquiry(CCommand& aCmd, TUint aMax, TUint aMin, TUint aLap, TUint aLength, TUint aCount) {
	aCmd.Put(aMax, 2);
	aCmd.Put(aMin, 2);
	Inquiry(aCmd, aLap, aLength, aCount);
}

void CCommands::ExitPeriodicInquiry(CCommand&) {
}

void CCommands::CreateConnection(
	CCommand& aCmd,
	const TDeviceAddress& aAddress,
	TUint aType,
	TUint aRepeat,
	TUint aMode,
	TUint aOffset,
	TUint aRole
) {
	aCmd.Address(aAddress);
	aCmd.Put(aType, 2);
	aCmd.Byte(aRepeat);
	aCmd.Byte(aMode);
	aCmd.Put(aOffset & 0x8000 ? aOffset : 0, 2);
	aCmd.Byte(aRole);
}

void CCommands::AddSco(CCommand& aCmd, TUint aHandle, TUint aType) {
	aCmd.Put(aHandle, 2);
	aCmd.Put(aType, 2);
}

void CCommands::SetupSync(
	CCommand& aCmd,
	TUint aHandle,
	TUint aTx,
	TUint aRx,
	TUint aLatency,
	TUint aVoice,
	TUint aRetransmit,
	TUint aTypes
) {
	aCmd.Put(aHandle, 2);
	SyncParams(aCmd, aTx, aRx, aLatency, aVoice, aRetransmit, aTypes);
}

void CCommands::AcceptSync(
	CCommand& aCmd,
	const TDeviceAddress& aAddress,
	TUint aTx,
	TUint aRx,
	TUint aLatency,
	TUint aVoice,
	TUint aRetransmit,
	TUint aTypes
) {
	aCmd.Address(aAddress);
	SyncParams(aCmd, aTx, aRx, aLatency, aVoice, aRetransmit, aTypes);
}

void CCommands::RejectSync(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aReason) {
	aCmd.Address(aAddress);
	aCmd.Byte(aReason);
}

void CCommands::AcceptConnection(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aRole) {
	aCmd.Address(aAddress);
	aCmd.Byte(aRole);
}

void CCommands::RejectConnection(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aReason) {
	aCmd.Address(aAddress);
	aCmd.Byte(aReason);
}

void CCommands::LinkKeyReply(CCommand& aCmd, const TDeviceAddress& aAddress, const TDesC8& aKey) {
	aCmd.Address(aAddress);
	aCmd.Reverse(aKey.Ptr(), aKey.Length());
}

void CCommands::LinkKeyNegative(CCommand& aCmd, const TDeviceAddress& aAddress) {
	aCmd.Address(aAddress);
}

void CCommands::PinReply(CCommand& aCmd, const TDeviceAddress& aAddress, const TDesC8& aPin) {
	aCmd.Address(aAddress);
	aCmd.iPacket.Append(aPin.Left(17));
	aCmd.iPacket.AppendFill(0, 17 - Min(17, aPin.Length()));
}

void CCommands::PinNegative(CCommand& aCmd, const TDeviceAddress& aAddress) {
	aCmd.Address(aAddress);
}

void CCommands::Disconnect(CCommand& aCmd, TUint aHandle, TUint aReason) {
	aCmd.Put(aHandle, 2);
	aCmd.Byte(aReason);
}

void CCommands::ChangePacketType(CCommand& aCmd, TUint aHandle, TUint aTypes) {
	aCmd.Put(aHandle, 2);
	aCmd.Put(aTypes, 2);
}

void CCommands::Authenticate(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::Encrypt(CCommand& aCmd, TUint aHandle, TUint aEnable) {
	aCmd.Put(aHandle, 2);
	aCmd.Byte(aEnable);
}

void CCommands::ChangeLinkKey(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::MasterLinkKey(CCommand& aCmd, TUint aFlag) {
	aCmd.Byte(aFlag);
}

void CCommands::RemoteFeatures(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::RemoteVersion(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::RemoteName(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aRepeat, TUint aMode, TUint aOffset) {
	aCmd.Address(aAddress);
	aCmd.Byte(aRepeat);
	aCmd.Byte(aMode);
	aCmd.Put(aOffset & 0x8000 ? aOffset : 0, 2);
}

void CCommands::ReadClockOffset(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::WriteLinkPolicy(CCommand& aCmd, TUint aHandle, TUint aPolicy) {
	aCmd.Put(aHandle, 2);
	aCmd.Put(aPolicy, 2);
}

void CCommands::Hold(CCommand& aCmd, TUint aHandle, TUint aMax, TUint aMin) {
	aCmd.Put(aHandle, 2);
	aCmd.Put(aMax, 2);
	aCmd.Put(aMin, 2);
}

void CCommands::Sniff(CCommand& aCmd, TUint aHandle) {
	Hold(aCmd, aHandle, 800, 800);
	aCmd.Put(4, 2);
	aCmd.Put(1, 2);
}

void CCommands::ExitSniff(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::Park(CCommand& aCmd, TUint aHandle, TUint aMax, TUint aMin) {
	Hold(aCmd, aHandle, aMax, aMin);
}

void CCommands::ExitPark(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::DiscoverRole(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::SwitchRole(CCommand& aCmd, TUint aRole, const TDeviceAddress& aAddress) {
	aCmd.Address(aAddress);
	aCmd.Byte(aRole);
}

void CCommands::SetEventMask(CCommand& aCmd, const TUint32* aMask) {
	aCmd.Put(aMask[0], 4);
	aCmd.Put(aMask[1], 4);
}

void CCommands::Reset(CCommand&) {
}

void CCommands::SetEventFilter(CCommand& aCmd, const TEventFilter& aFilter) {
	aCmd.Byte(aFilter.iType);
	if (!aFilter.iType)
		return;
	aCmd.Byte(aFilter.iCondition);
	if (aFilter.iCondition == 1) {
		aCmd.Put(aFilter.iClass, 3);
		aCmd.Put(aFilter.iMask, 3);
	} else if (aFilter.iCondition == 2) {
		aCmd.Address(aFilter.iAddress);
	}
	if (aFilter.iType == 2)
		aCmd.Byte(aFilter.iAccept);
}

void CCommands::Flush(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::CreateNewUnitKey(CCommand&) {
}

void CCommands::ReadStoredKey(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aAll) {
	aCmd.Address(aAddress);
	aCmd.Byte(aAll);
}

void CCommands::WriteStoredKey(CCommand& aCmd, const TDeviceAddress& aAddress, const TDesC8& aKey) {
	aCmd.Byte(1);
	LinkKeyReply(aCmd, aAddress, aKey);
}

void CCommands::DeleteStoredKey(CCommand& aCmd, const TDeviceAddress& aAddress, TUint aAll) {
	aCmd.Address(aAddress);
	aCmd.Byte(aAll);
}

void CCommands::WriteName(CCommand& aCmd, const TDesC8& aName) {
	aCmd.iPacket.Append(aName.Left(248));
	aCmd.iPacket.AppendFill(0, 248 - Min(248, aName.Length()));
}

void CCommands::ReadName(CCommand&) {
}

void CCommands::ReadAcceptTimeout(CCommand&) {
}

void CCommands::WriteAcceptTimeout(CCommand& aCmd, TUint aTimeout) {
	aCmd.Put(aTimeout, 2);
}

void CCommands::ReadPageTimeout(CCommand&) {
}

void CCommands::WritePageTimeout(CCommand& aCmd, TUint aTimeout) {
	aCmd.Put(aTimeout, 2);
}

void CCommands::ReadScanEnable(CCommand&) {
}

void CCommands::WriteScanEnable(CCommand& aCmd, TUint aMode) {
	aCmd.Byte(aMode);
}

void CCommands::ReadInquiryCodes(CCommand&) {
}

void CCommands::WriteInquiryCodes(CCommand& aCmd, TInt aCount, const TUint* aCodes) {
	aCmd.Byte(aCount);
	for (TInt i = 0; i < aCount; ++i)
		aCmd.Put(aCodes[i], 3);
}

void CCommands::ReadSupportedCodes(CCommand&) {
}

void CCommands::ReadAuthentication(CCommand&) {
}

void CCommands::WriteAuthentication(CCommand& aCmd, TUint aMode) {
	aCmd.Byte(aMode);
}

void CCommands::ReadEncryption(CCommand&) {
}

void CCommands::WriteEncryption(CCommand& aCmd, TUint aMode) {
	aCmd.Byte(aMode);
}

void CCommands::ReadClass(CCommand&) {
}

void CCommands::WriteClass(CCommand& aCmd, TUint aClass) {
	aCmd.Put(aClass, 3);
}

void CCommands::ReadVoice(CCommand&) {
}

void CCommands::WriteVoice(CCommand& aCmd, TUint aVoice) {
	aCmd.Put(aVoice, 2);
}

void CCommands::ReadVersion(CCommand&) {
}

void CCommands::ReadFeatures(CCommand&) {
}

void CCommands::ReadBufferSize(CCommand&) {
}

void CCommands::ReadCountry(CCommand&) {
}

void CCommands::ReadAddress(CCommand&) {
}

void CCommands::SetFlowControl(CCommand& aCmd, TUint aMode) {
	aCmd.Byte(aMode);
}

void CCommands::CompletedPackets(CCommand& aCmd, TInt aCount, const TUint16* aHandles, const TUint16* aCounts) {
	aCmd.Byte(aCount);
	for (TInt i = 0; i < aCount; ++i) {
		aCmd.Put(aHandles[i], 2);
		aCmd.Put(aCounts[i], 2);
	}
}

void CCommands::HostBufferSize(CCommand& aCmd, TUint aAcl, TUint aSco, TUint aAclCount, TUint aScoCount) {
	aCmd.Put(aAcl, 2);
	aCmd.Byte(aSco);
	aCmd.Put(aAclCount, 2);
	aCmd.Put(aScoCount, 2);
}

void CCommands::WriteSupervisionTimeout(CCommand& aCmd, TUint aHandle, TUint aTimeout) {
	aCmd.Put(aHandle, 2);
	aCmd.Put(aTimeout, 2);
}

void CCommands::Vendor(CCommand& aCmd, const TDesC8& aPacket) {
	if (aPacket.Length() >= 3 && aPacket.Length() <= 258) {
		aCmd.iPacket.SetLength(1);
		aCmd.iPacket.Append(aPacket);
	}
}

void CCommands::Reserved() {
}

TInt CCommands::AclOverhead() {
	return 1 + sizeof(TAclHeader);
}

TInt CCommands::ScoOverhead() {
	return 5;
}

void CCommands::SetAfh(CCommand& aCmd, const TDesC8& aMap) {
	aCmd.Reverse(aMap.Ptr(), aMap.Length());
}

void CCommands::ReadAfh(CCommand& aCmd, TUint aHandle) {
	aCmd.Put(aHandle, 2);
}

void CCommands::WriteAfh(CCommand& aCmd, TBool aEnable) {
	aCmd.Byte(aEnable != 0);
}

void CCommands::ReadAfhMode(CCommand&) {
}

void CCommands::SyncParams(
	CCommand& aCmd,
	TUint aTx,
	TUint aRx,
	TUint aLatency,
	TUint aVoice,
	TUint aRetransmit,
	TUint aTypes
) {
	aCmd.Put(aTx, 4);
	aCmd.Put(aRx, 4);
	aCmd.Put(aLatency, 2);
	aCmd.Put(aVoice, 2);
	aCmd.Byte(aRetransmit);
	aCmd.Put(aTypes, 2);
}
