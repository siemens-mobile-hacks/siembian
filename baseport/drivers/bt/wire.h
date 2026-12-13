#ifndef SIMBA_HCI_WIRE_H
#define SIMBA_HCI_WIRE_H

#include <e32base.h>

enum THciOpcode {
	EOpInquiry = 0x0401,
	EOpInquiryCancel = 0x0402,
	EOpPeriodicInquiry = 0x0403,
	EOpExitPeriodicInquiry = 0x0404,
	EOpCreateConnection = 0x0405,
	EOpDisconnect = 0x0406,
	EOpAddSco = 0x0407,
	EOpLinkKeyReply = 0x040b,
	EOpLinkKeyNegative = 0x040c,
	EOpPinReply = 0x040d,
	EOpPinNegative = 0x040e,
	EOpAuthenticate = 0x0411,
	EOpEncrypt = 0x0413,
	EOpRemoteName = 0x0419,
	EOpRemoteFeatures = 0x041b,
	EOpRemoteVersion = 0x041d,
	EOpReadClockOffset = 0x041f,
	EOpSetupSync = 0x0428,
	EOpRole = 0x0809,
	EOpLinkPolicy = 0x080d,
	EOpEventMask = 0x0c01,
	EOpReset = 0x0c03,
	EOpEventFilter = 0x0c05,
	EOpFlushed = 0x0c08,
	EOpCreateNewUnitKey = 0x0c0b,
	EOpReadKeys = 0x0c0d,
	EOpWriteKeys = 0x0c11,
	EOpDeleteKeys = 0x0c12,
	EOpWriteName = 0x0c13,
	EOpReadName = 0x0c14,
	EOpReadAcceptTimeout = 0x0c15,
	EOpAcceptTimeout = 0x0c16,
	EOpReadPageTimeout = 0x0c17,
	EOpPageTimeout = 0x0c18,
	EOpReadScan = 0x0c19,
	EOpWriteScan = 0x0c1a,
	EOpReadAuthentication = 0x0c1f,
	EOpWriteAuthentication = 0x0c20,
	EOpReadEncryption = 0x0c21,
	EOpWriteEncryption = 0x0c22,
	EOpReadClass = 0x0c23,
	EOpWriteClass = 0x0c24,
	EOpReadVoice = 0x0c25,
	EOpWriteVoice = 0x0c26,
	EOpFlowControl = 0x0c31,
	EOpHostBufferSize = 0x0c33,
	EOpCompletedPackets = 0x0c35,
	EOpSupervision = 0x0c37,
	EOpSupportedCodes = 0x0c38,
	EOpReadInquiryCodes = 0x0c39,
	EOpWriteInquiryCodes = 0x0c3a,
	EOpSetAfh = 0x0c3f,
	EOpReadAfhMode = 0x0c48,
	EOpWriteAfh = 0x0c49,
	EOpReadVersion = 0x1001,
	EOpFeatures = 0x1003,
	EOpReadBufferSize = 0x1005,
	EOpCountry = 0x1007,
	EOpReadAddress = 0x1009,
	EOpReadAfh = 0x1406,
};

enum THciEvent {
	EEvInquiryComplete = 0x01,
	EEvInquiryResult = 0x02,
	EEvConnected = 0x03,
	EEvConnectionRequest = 0x04,
	EEvDisconnected = 0x05,
	EEvAuthenticated = 0x06,
	EEvRemoteName = 0x07,
	EEvEncryption = 0x08,
	EEvLinkKeyChanged = 0x09,
	EEvMasterKey = 0x0a,
	EEvRemoteFeatures = 0x0b,
	EEvRemoteVersion = 0x0c,
	EEvCommandComplete = 0x0e,
	EEvCommandStatus = 0x0f,
	EEvHardwareError = 0x10,
	EEvFlush = 0x11,
	EEvRoleChange = 0x12,
	EEvCompleted = 0x13,
	EEvModeChange = 0x14,
	EEvPinRequest = 0x16,
	EEvKeyRequest = 0x17,
	EEvKeyNotification = 0x18,
	EEvOverflow = 0x1a,
	EEvMaxSlots = 0x1b,
	EEvClockOffset = 0x1c,
	EEvPacketType = 0x1d,
	EEvQosViolation = 0x1e,
	EEvPageMode = 0x1f,
	EEvPageRepeat = 0x20,
	EEvSyncConnected = 0x2c,
	EEvSyncChanged = 0x2d,
	EEvVendor = 0xff,
};

const TInt KInvalidParameters = 0x12;
const TUint KUnknownHandle = 0xbadc;

#pragma pack(push, 1)
struct TCommandHeader {
	TUint8 iType;
	TUint16 iOpcode;
	TUint8 iLength;
};

struct TEventHeader {
	TUint8 iCode;
	TUint8 iLength;
};

struct TH4EventHeader {
	TUint8 iType;
	TEventHeader iEvent;
};

struct TDataHeader {
	TUint16 iHandleFlags;
};

struct TAclHeader {
	TUint16 iHandleFlags;
	TUint16 iLength;
};

struct TScoHeader {
	TUint16 iHandleFlags;
	TUint8 iLength;
};

struct TCommandComplete {
	TUint8 iCredits;
	TUint16 iOpcode;
	TUint8 iStatus;
};

struct TCommandStatus {
	TUint8 iStatus;
	TUint8 iCredits;
	TUint16 iOpcode;
};

struct TWireAddress {
	TUint8 iBytes[6];
};

struct TWireClass {
	TUint8 iBytes[3];
};

struct TWireInquiry {
	TWireAddress iAddress;
	TUint8 iRepeat;
	TUint8 iPeriod;
	TUint8 iMode;
	TWireClass iClass;
	TUint16 iOffset;
};

struct TWireStatusHandle {
	TUint8 iStatus;
	TUint16 iHandle;
};

struct TWireModeChange {
	TWireStatusHandle iLink;
	TUint8 iMode;
	TUint16 iInterval;
};

struct TWireRoleChange {
	TUint8 iStatus;
	TWireAddress iAddress;
	TUint8 iRole;
};

struct TWireConnection {
	TUint8 iStatus;
	TUint16 iHandle;
	TWireAddress iAddress;
	TUint8 iType;
	TUint8 iEncryption;
};

struct TWireRequest {
	TWireAddress iAddress;
	TWireClass iClass;
	TUint8 iType;
};

struct TWireVersion {
	TUint8 iVersion;
	TUint16 iManufacturer;
	TUint16 iSubversion;
};

struct TWireLocalVersion {
	TUint8 iVersion;
	TUint16 iRevision;
	TWireVersion iLmp;
};

struct TWireBuffers {
	TUint16 iAclSize;
	TUint8 iScoSize;
	TUint16 iAclCount;
	TUint16 iScoCount;
};

struct TWireKey {
	TWireAddress iAddress;
	TUint8 iKey[16];
	TUint8 iType;
};

struct TWireCompleted {
	TUint16 iHandle;
	TUint16 iCount;
};

struct TWireSync {
	TUint8 iStatus;
	TUint16 iHandle;
	TWireAddress iAddress;
	TUint8 iType;
	TUint8 iInterval;
	TUint8 iWindow;
	TUint16 iRx;
	TUint16 iTx;
	TUint8 iAirMode;
};

struct TWireSyncChange {
	TUint8 iStatus;
	TUint16 iHandle;
	TUint8 iInterval;
	TUint8 iWindow;
	TUint16 iRx;
	TUint16 iTx;
};
#pragma pack(pop)

__ASSERT_COMPILE(sizeof(TH4EventHeader) == 3);
__ASSERT_COMPILE(sizeof(TAclHeader) == 4);
__ASSERT_COMPILE(sizeof(TScoHeader) == 3);
__ASSERT_COMPILE(sizeof(TWireStatusHandle) == 3);
__ASSERT_COMPILE(sizeof(TWireModeChange) == 6);
__ASSERT_COMPILE(sizeof(TWireRoleChange) == 8);
__ASSERT_COMPILE(sizeof(TCommandHeader) == 4);
__ASSERT_COMPILE(sizeof(TCommandComplete) == 4);
__ASSERT_COMPILE(sizeof(TCommandStatus) == 4);
__ASSERT_COMPILE(sizeof(TWireLocalVersion) == 8);
__ASSERT_COMPILE(sizeof(TWireBuffers) == 7);
__ASSERT_COMPILE(sizeof(TWireInquiry) == 14);
__ASSERT_COMPILE(sizeof(TWireConnection) == 11);
__ASSERT_COMPILE(sizeof(TWireSync) == 17);

#endif
