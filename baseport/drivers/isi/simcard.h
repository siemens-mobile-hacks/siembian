#ifndef __SIMCARD_H__
#define __SIMCARD_H__

#include <kernel/kernel.h>

class DPmb8876Sim;

enum TSimFile {
	EMasterFile = 0x3F00,
	EDedicatedTelecom = 0x7F10,
	EDedicatedGsm = 0x7F20,
	EDedicatedOrange = 0x7F40,
	ELanguagePreference = 0x6F05,
	EImsi = 0x6F07,
	EVoiceMessageWaiting = 0x6F11,
	ECallForwarding = 0x6F13,
	EOperatorName = 0x6F14,
	ECustomerServiceProfile = 0x6F15,
	EServiceTable = 0x6F38,
	EAdn = 0x6F3A,
	EFdn = 0x6F3B,
	ESms = 0x6F3C,
	EMsisdn = 0x6F40,
	ESmsp = 0x6F42,
	ELnd = 0x6F44,
	EServiceProvider = 0x6F46,
	ECellBroadcastDownload = 0x6F48,
	EExt1 = 0x6F4A,
	EExt2 = 0x6F4B,
	EDynamicFlags = 0x6F9F,
	EAdministrativeData = 0x6FAD,
	EEmergencyCodes = 0x6FB7
};

enum TSimChv {
	ESimChv1 = 1,
	ESimChv2 = 2
};

struct TSimPinStatus {
	TBool iInitialized;
	TBool iUnblockKnown;
	TUint8 iUnblockAttempts;
	TUint8 iAttempts;
};

enum TSimPinCommand {
	ESimVerifyChv = 0x20,
	ESimChangeChv = 0x24,
	ESimDisableChv = 0x26,
	ESimEnableChv = 0x28,
	ESimUnblockChv = 0x2C
};

enum TSimServiceNumber {
	EAdnService = 2,
	EFdnService = 3,
	ESmspService = 12,
	EProactiveSimService = 29,
	EMoSmsControlService = 37,
	ESpdiService = 56
};

const TInt KSimMaxCbmidSize = 254;
const TInt KSimSmsSize = 176;

class TSimCard {
public:
	TInt Open(TDfc* aRecovery = NULL);
	void Close(TInt aResult = KErrNotReady);
	TInt iResult;
	TInt RefreshFiles();
	TInt TerminalProfile(const TDesC8& aProfile);
	TInt Fetch(TDes8& aCommand);
	TInt TerminalResponse(const TDesC8& aResponse);
	TInt MenuSelection(TUint8 aItem, TBool aHelp);
	TInt ExecutePinCommand(TSimChv aChv, TSimPinCommand aCommand, const TDesC8& aCode, const TDesC8& aNewPin);
	TBool IsFileMissing(TUint16 aId) const;
	TBool ServiceActive(TInt aService) const;
	TInt SetPrimaryLine(TBool aPrimary);
	TInt UpdateCphsFlags(TSimFile aFile, const TDesC8& aFlags);
	TInt FdnStatus(TBool& aEnabled);
	TInt SetFdnEnabled(TBool aEnabled);
	TInt SelectRecords(TSimFile aFile);
	TInt ReadRecord(TInt aIndex, TDes8& aRecord);
	TInt UpdateRecord(TInt aIndex, const TDesC8& aRecord);
	TInt RecordSize() const { return iRecordSize; }
	TInt SmsCapacity();
	TInt ReadSms(TUint8 aIndex, TDes8& aRecord);
	TBool SmsMatches(TUint8 aIndex, const TDesC8& aRecord);
	TInt UpdateSms(TUint8 aIndex, const TDesC8& aRecord);
	TBool iPinEnabled;
	TBool iPinRequired;
	TSimPinStatus iPin1;
	TSimPinStatus iPin2;
	TBuf8<9> iImsi;
	TBuf8<32> iAdministrativeData;
	TBuf8<3> iHplmn;
	TBuf8<255> iEmergencyCodes;
	TBuf8<17> iSpn;
	TBuf8<254> iOns;
	TBuf8<KSimMaxCbmidSize> iCbmid;
	TBuf8<32> iLanguages;
	TBuf8<32> iServices;
	TBuf8<2> iVoiceMessageWaiting;
	TBuf8<2> iCallForwarding;
	TBuf8<32> iCsp;
	TBuf8<1> iDynamicFlags;
private:
	TInt Command(TUint8 aIns, TUint8 aP1, TUint8 aP2, const TDesC8& aSend, TDes8& aReceive);
	TInt SendToolkit(TUint8 aIns, const TDesC8& aData);
	TInt SelectGsm();
	TInt SelectAdnForFdn(TBool& aEnabled);
	TInt SelectTelecomFile(TSimFile aFile, TDes8& aInfo);
	TInt Select(TUint16 aId, TDes8& aInfo);
	TInt ReadFile(TUint16 aId, TDes8& aData);
	TInt ReadOptionalFile(TUint16 aId, TDes8& aData);
	void ClearFiles();
	TInt ReadFiles();
	TInt ReadDynamicFlags();
	TInt UpdateBinary(TSimFile aFile, const TDesC8& aUpdated, TDes8& aCurrent);

	TInt iFetchLength;
	TUint16 iRecordFile;
	TInt iRecordSize;
	TInt iRecordCount;
	TUint8 iEmptySms[32];
	TUint8 iMissingFiles[32];
	DPmb8876Sim* iSim;
	TDfc* iRecovery;
};

#endif
