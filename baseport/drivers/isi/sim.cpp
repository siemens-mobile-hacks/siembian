#include "isi.h"
#include "simcard.h"
#include "simhistory.h"
#include "simadn.h"
#include "simalpha.h"
#include "simcsp.h"
#include "simsms.h"
#include "sms.h"

const TUint8 KResourceSim = 0x09;
const TInt KIsiMaxFieldSize = 80;
const TUint8 KResourceSecurity = 0x08;

enum TSimCphsBlock {
	ESimVoiceMessageWaiting = 0x01A4,
	ESimCallForwarding = 0x01A6
};

enum TSimMessage {
	ESimPinStatusReq = 0x09,
	ESimPinStatusResp = 0x0A,
	ESimServiceReq = 0x13,
	ESimServiceResp = 0x14,
	ESimReadHplmnReq = 0x19,
	ESimReadHplmnResp = 0x1A,
	ESimReadImsiReq = 0x1D,
	ESimReadImsiResp = 0x1E,
	ESimProviderReq = 0x21,
	ESimProviderResp = 0x22,
	ESimPbInfoReq = 0x23,
	ESimPbInfoResp = 0x24,
	ESimDynamicFlagsReq = 0x29,
	ESimDynamicFlagsResp = 0x2A,
	ESimFlagsReq = 0x2B,
	ESimFlagsResp = 0x2C,
	ESimIndicatorsReq = 0x2D,
	ESimIndicatorsResp = 0x2E,
	ESimReadCspReq = 0x31,
	ESimReadCspResp = 0x32,
	ESimOperatorReq = 0x33,
	ESimOperatorResp = 0x34,
	ESimCompareImsiReq = 0x3B,
	ESimCompareImsiResp = 0x3C,
	ESimCipherIndicatorReq = 0x60,
	ESimCipherIndicatorResp = 0x61,
	ESimHomeZoneReq = 0x62,
	ESimHomeZoneResp = 0x63,
	ESimReadFieldReq = 0xBA,
	ESimReadFieldResp = 0xBB,
	ESimSmsReq = 0xBC,
	ESimSmsResp = 0xBD,
	ESimStatusReq = 0xC0,
	ESimStatusResp = 0xC1,
	ESimPbReq = 0xDC,
	ESimPbResp = 0xDD,
	ESimRefreshReq = 0xE2,
	ESimRefreshResp = 0xE3,
	ESimRegistrationReq = 0xE4,
	ESimRegistrationResp = 0xE5,
	ESimInd = 0xEF
};

enum TSimService {
	ESimCardStatus = 0x00,
	ESimPin = 0x01,
	ESimRegister = 0x01,
	ESimUnregister = 0x02,
	ESimRefreshAllowed = 0x03,
	ESimRefreshDenied = 0x04,
	ESimRefreshDone = 0x05,
	ESimRefreshFailed = 0x06,
	ESimWriteFlags = 0x01,
	ESimReadFlags = 0x02,
	ESimWriteIndicators = 0x03,
	ESimReadIndicators = 0x04,
	ESimProviderDisplay = 0x01,
	ESimServiceTable = 0x11,
	ESimCbTopicInfo = 0x25,
	ESimProviderName = 0x2C,
	ESimImsi = 0x2D,
	ESimHplmn = 0x2F,
	ESimReadDynamicFlags = 0x35,
	ESimWriteDynamicFlags = 0x36,
	ESimOperatorName = 0x3E,
	ESimHomeZoneParameters = 0x4C,
	ESimHomeZoneCache = 0x4D,
	ESimCsp = 0x3B,
	ESimAdnInfo = 0x6E,
	ESimFdnInfo = 0x6F,
	ESimReadField = 0x64,
	ESimPinStatus = 0x97,
	ESimNoService = 0xFA
};

enum TSimPbService {
	ESimPbRead = 0x0F,
	ESimPbWrite = 0x10,
	ESimPbConfig = 0x11,
	ESimPbSelect = 0x13
};

enum TSimPbBlock {
	EPbAdn = 0xC8,
	EPbAdnConfig = 0xD0,
	EPbFdnConfig = 0xD3,
	EPbConfig1 = 0xD7,
	EPbConfig3 = 0xD8,
	EPbDeleteAll = 0xDB,
	EPbDelete = 0xDC,
	EPbFdn = 0xDE,
	EPbFdnStatus = 0xDF,
	EPbInfo = 0xE4,
	EPbSelection = 0xF6,
	EPbPhase1 = 0xF8,
	EPbPhase2 = 0xF9,
	EPbPhase3 = 0xFA,
	EPbStatus = 0xFB,
	EPbLocation = 0xFE,
	EPbSearch = 0xFF,
	EPbMsisdn = 0x100
};

enum TSimSmsService {
	ESimSmsInfo = 1,
	ESimSmsRead = 2,
	ESimSmsWrite = 3,
	ESimSmsDelete = 4,
	ESimSmsSetStatus = 5
};

enum TSecurityMessage {
	ESecCodeStateReq = 0x01,
	ESecCodeStateOk = 0x02,
	ESecCodeStateFail = 0x03,
	ESecChangeReq = 0x04,
	ESecChangeOk = 0x05,
	ESecChangeFail = 0x06,
	ESecVerifyReq = 0x07,
	ESecVerifyOk = 0x08,
	ESecVerifyFail = 0x09,
	ESecStateInd = 0x10,
	ESecStateReq = 0x11,
	ESecStateResp = 0x12
};

enum TSimStatus {
	ESimOk = 0x01,
	ESimVerifyRequired = 0x02,
	ESimDisconnected = 0x06,
	ESimRejected = 0x07,
	ESimUpdateImpossible = 0x10,
	ESimSmsStoreUnavailable = 0x14,
	ESimEndOfBook = 0x16,
	ESimFdnEnabled = 0x19,
	ESimFdnDisabled = 0x1A,
	ESimNotOk = 0x1C,
	ESimNoPinRequired = 0x20,
	ESimPinBlocked = 0x22,
	ESimPinPermanentlyBlocked = 0x23,
	ESimDataNotAvailable = 0x24,
	ESimImsiEqual = 0x2A,
	ESimImsiNotEqual = 0x2B,
	ESimInvalidLocation = 0x2C,
	ESimSmsSlotEmpty = 0x2D,
	ESimCipherIndicatorEnabled = 0x30,
	ESimCipherIndicatorDisabled = 0x31,
	ESimInvalidFile = 0x45,
	ESimServiceUnavailable = 0x50,
	ESimUnknownService = 0xFA,
	ESimNotReady = 0xFB
};

enum TSecurityCause {
	ESecCodeRequired = 0x01,
	ESecPinRequired = 0x02,
	ESecPukRequired = 0x03,
	ESecStartupOk = 0x05,
	ESecIncorrectCode = 0x06,
	ESecInvalidCode = 0x07,
	ESecBlocked = 0x08,
	ESecSimOwned = 0x12,
	ESecSimNotOwned = 0x13,
	ESecNoSim = 0x16,
	ESecSimRejected = 0x1A,
	ESecInvalidSim = 0x1E,
	ESecUnknownCause = 0xFF
};

enum TSecurityCode {
	ESecPin = 2,
	ESecPuk = 3,
	ESecPin2 = 4,
	ESecPuk2 = 5
};

enum TSecurityAction {
	ESecDisable = 0,
	ESecEnable = 1,
	ESecQuery = 4
};

const TInt KSecCodeSize = 11;

struct TSimRequest {
	TSimMessage iRequest;
	TSimService iService;
	TInt iLength;
	TSimMessage iResponse;
};

const TSimRequest KSimRequests[] = {
	{ESimPinStatusReq, ESimPinStatus, 2, ESimPinStatusResp},
	{ESimStatusReq, ESimCardStatus, 2, ESimStatusResp},
	{ESimStatusReq, ESimPin, 2, ESimStatusResp},
	{ESimCompareImsiReq, ESimNoService, 2, ESimCompareImsiResp},
	{ESimCipherIndicatorReq, ESimNoService, 1, ESimCipherIndicatorResp},
	{ESimPbInfoReq, ESimCbTopicInfo, 1, ESimPbInfoResp},
	{ESimReadCspReq, ESimCsp, 3, ESimReadCspResp},
	{ESimDynamicFlagsReq, ESimReadDynamicFlags, 2, ESimDynamicFlagsResp},
	{ESimDynamicFlagsReq, ESimWriteDynamicFlags, 6, ESimDynamicFlagsResp},
	{ESimFlagsReq, ESimWriteFlags, 14, ESimFlagsResp},
	{ESimIndicatorsReq, ESimWriteIndicators, 14, ESimIndicatorsResp},
	{ESimFlagsReq, ESimReadFlags, 2, ESimFlagsResp},
	{ESimIndicatorsReq, ESimReadIndicators, 2, ESimIndicatorsResp},
	{ESimReadHplmnReq, ESimHplmn, 2, ESimReadHplmnResp},
	{ESimReadImsiReq, ESimImsi, 2, ESimReadImsiResp},
	{ESimReadFieldReq, ESimReadField, 16, ESimReadFieldResp}
};
const TInt KSimRequestCount = sizeof(KSimRequests) / sizeof(KSimRequests[0]);

class DSimServer : public DBase, public MIsiServer {
public:
	DSimServer() : iSms(iCard), iRecovery(Recover, this, IsiRouter::DfcQ(), 1),
		iRouteReleased(ResumeRecovery, this, IsiRouter::DfcQ(), 1),
		iSearchDfc(SearchDfc, this, IsiRouter::DfcQ(), 0) {}
	virtual void HandleRequest(const TIsiFrame& aRequest);
	virtual void SessionClosed(TUint aSession);
	TSimCard iCard;
	DSmsServer iSms;
	TDfc iRecovery;
	TDfc iRouteReleased;
private:
	TBool iRecoveryDeferred;
	static void ResumeRecovery(TAny* aServer);
	TDfc iSearchDfc;
	TIsiFrame iSearch;
	TSimAdnUpdate iAdnUpdate;
	TInt iNextRecord;
	TBool iResetLocked;
	static void SearchDfc(TAny* aServer);
	void ContinueSearch(const TIsiFrame& aRequest, TInt aIndex);
	void FinishUpdate(const TIsiFrame& aRequest, TInt aIndex, TInt aResult, TBool aDelete);
	void UpdateContact(const TIsiFrame& aRequest, TInt aIndex);
	void ReadContact(const TIsiFrame& aRequest, TInt aIndex, TBool aSearch);
	TSimStatus UpdateFdnStatus(const TIsiFrame& aRequest, const TDesC8& aPayload);
	void HandlePhonebook(const TIsiFrame& aRequest);
	TSimStatus PhonebookConfig(TUint8 aPhase, TDes8& aReply);
	void HandleSms(const TIsiFrame& aRequest);
	TInt UpdateSms(const TIsiFrame& aRequest, TDes8& aRecord, TBool& aRecovered);
	TInt WriteSms(TUint8 aIndex, const TDesC8& aRecord, TBool& aRecovered);
	void ResumeCard();
	static void Recover(TAny* aServer);
	void ResetCard(TBool aToolkit);
	void IndicateCardState();
	void HandleSecurity(const TIsiFrame& aRequest);
	void ReadField(const TUint8* aData, TDes8& aReply);
	TSimStatus PinStatus() const;
	TSecurityCause SecurityState() const;
};

static DSimServer* TheSimServer;
static TUint32 Pin2Session;
static TBool Pin2ForDirectory;

static void CommitPin2(const TIsiFrame& aRequest) {
	Pin2ForDirectory = EFalse;
	__e32_atomic_store_rel32(&Pin2Session, aRequest.iSenderSession);
}

static TBool AuthorizeFdn(const TIsiFrame& aRequest, TBool aDirectory) {
	if (__e32_atomic_load_acq32(&Pin2Session) != aRequest.iSenderSession || !IsiRouter::IsAttached(aRequest))
		return EFalse;
	if (aDirectory) {
		Pin2ForDirectory = ETrue;
	} else {
		if (Pin2ForDirectory)
			return EFalse;
		__e32_atomic_store_rel32(&Pin2Session, 0);
	}
	return ETrue;
}

void DSimServer::SessionClosed(TUint aSession) {
	if (__e32_atomic_load_acq32(&Pin2Session) == aSession)
		__e32_atomic_store_rel32(&Pin2Session, 0);
}

TBool SimIsPresent() {
	return TheSimServer && TheSimServer->iCard.iResult == KErrNone;
}

void SimCheckHistory() {
	if (SimIsPresent() && TheSimServer->iCard.iPinRequired &&
		(TheSimServer->iCard.iPin1.iAttempts || TheSimServer->iCard.iPin1.iUnblockAttempts))
		return;
	if (SimIsPresent())
		SimHistoryReady(TheSimServer->iCard.iImsi);
	else
		SimHistoryReady(KNullDesC8);
}

const TDesC8& SimEmergencyNumbers() {
	if (!SimIsPresent())
		return KNullDesC8;
	return TheSimServer->iCard.iEmergencyCodes;
}

TBool SimAccessAllowed(const TDesC8& aFrame) {
	TUint8 resource = aFrame[EIsiResource];
	TUint8 message = aFrame[EIsiMessage];
	if (resource == KResourceSat || (resource == KResourceSim && message == ESimRefreshReq))
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("SIM Toolkit"));
	if (resource == KResourceSms)
		return SmsAccessAllowed(message);
	if (resource == KResourceSim && (message == ESimPbReq || message == ESimPbInfoReq)) {
		if (message == ESimPbReq && aFrame.Length() > EIsiData && aFrame[EIsiData] == ESimPbWrite)
			return Kern::CurrentThreadHasCapability(ECapabilityWriteUserData, __PLATSEC_DIAGNOSTIC_STRING("Update SIM phonebook"));
		return Kern::CurrentThreadHasCapability(ECapabilityReadUserData, __PLATSEC_DIAGNOSTIC_STRING("Read SIM phonebook"));
	}
	if (resource == KResourceSim && message == ESimSmsReq) {
		if (aFrame.Length() > EIsiData && aFrame[EIsiData] >= ESimSmsWrite)
			return Kern::CurrentThreadHasCapability(ECapabilityWriteUserData, __PLATSEC_DIAGNOSTIC_STRING("Update SIM messages"));
		return Kern::CurrentThreadHasCapability(ECapabilityReadUserData, __PLATSEC_DIAGNOSTIC_STRING("Read SIM messages"));
	}
	if (resource == KResourceSim && (message == ESimFlagsReq || message == ESimIndicatorsReq)) {
		if (aFrame.Length() > EIsiData && (aFrame[EIsiData] == ESimWriteFlags || aFrame[EIsiData] == ESimWriteIndicators))
			return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Update SIM indicators"));
		return Kern::CurrentThreadHasCapability(ECapabilityReadDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Read SIM indicators"));
	}
	if (resource == KResourceSim && message == ESimDynamicFlagsReq &&
		aFrame.Length() > EIsiData && aFrame[EIsiData] == ESimWriteDynamicFlags) {
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Select SIM line"));
	}
	if (resource == KResourceSim && message == ESimReadImsiReq)
		return Kern::CurrentThreadHasCapability(ECapabilityReadDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Read SIM identity"));
	if (resource == KResourceSecurity) {
		TBool setLock = message == ESecCodeStateReq && aFrame.Length() > EIsiData + 1 && aFrame[EIsiData + 1] != ESecQuery;
		if (setLock || message == ESecChangeReq || message == ESecVerifyReq)
			return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Manage SIM PIN"));
	}
	return ETrue;
}

static void IndicateReady(TIsiDelivery aDelivery = EIsiOncePerSubscription) {
	_LIT8(KReady, "\x0d\x0b\x08\x00\x00");
	IsiRouter::Indicate(KResourceSim, ESimInd, KReady, aDelivery);
}

TSimStatus DSimServer::PinStatus() const {
	if (iCard.iPin1.iAttempts)
		return ESimVerifyRequired;
	return iCard.iPin1.iUnblockKnown && !iCard.iPin1.iUnblockAttempts ? ESimPinPermanentlyBlocked : ESimPinBlocked;
}

TSecurityCause DSimServer::SecurityState() const {
	if (iCard.iResult != KErrNone && iCard.iResult != KErrNotFound)
		return ESecInvalidSim;
	if (iCard.iResult == KErrNone && iCard.iPinRequired) {
		if (iCard.iPin1.iAttempts)
			return ESecPinRequired;
		return iCard.iPin1.iUnblockKnown && !iCard.iPin1.iUnblockAttempts ? ESecSimRejected : ESecPukRequired;
	}
	return ESecStartupOk;
}

void DSimServer::HandleSecurity(const TIsiFrame& aRequest) {
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TBuf8<6> data;
	if (message == ESecStateReq && length == 2) {
		data.Append(SecurityState());
		data.Append(SimPreviouslyUsed() ? ESecSimOwned : ESecSimNotOwned);
		IsiRouter::Reply(aRequest, ESecStateResp, data);
		return;
	}
	if (message == ESecCodeStateReq && (length == 2 || length == 2 + KSecCodeSize) &&
		aRequest.iData[EIsiData + 1] == ESecQuery) {
		TUint8 reply = ESecCodeStateFail;
		TUint8 selector = aRequest.iData[EIsiData];
		if (selector != ESecPin && selector != ESecPin2) {
			data.Append(ESecUnknownCause);
		} else if (iCard.iResult != KErrNone) {
			data.Append(iCard.iResult == KErrNotFound ? ESecNoSim : ESecInvalidSim);
		} else if (selector == ESecPin2 && !iCard.iPin2.iInitialized) {
			data.Append(ESecUnknownCause);
		} else if (selector == ESecPin2 && !iCard.iPin2.iAttempts && !iCard.iPin2.iUnblockAttempts) {
			data.Append(ESecBlocked);
		} else {
			reply = ESecCodeStateOk;
			data.Append(selector == ESecPin2 || iCard.iPinEnabled ? 1 : 0);
		}
		data.Append(0);
		IsiRouter::Reply(aRequest, reply, data);
		return;
	}
	const TUint8* payload = aRequest.iData + EIsiData;
	TSimPinCommand command;
	TUint8 success;
	TUint8 failure;
	TInt offset = 1;
	if (message == ESecCodeStateReq && length == 2 + KSecCodeSize && payload[1] <= ESecEnable) {
		command = payload[1] == ESecEnable ? ESimEnableChv : ESimDisableChv;
		success = ESecCodeStateOk;
		failure = ESecCodeStateFail;
		offset = 2;
	} else if (message == ESecChangeReq && length == 1 + 2 * KSecCodeSize) {
		command = ESimChangeChv;
		success = ESecChangeOk;
		failure = ESecChangeFail;
	} else if (message == ESecVerifyReq && length == 1 + 2 * KSecCodeSize) {
		command = payload[0] == ESecPuk || payload[0] == ESecPuk2 ? ESimUnblockChv : ESimVerifyChv;
		success = ESecVerifyOk;
		failure = ESecVerifyFail;
	} else {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	if (!IsiRouter::IsAttached(aRequest))
		return;
	TBool unblock = command == ESimUnblockChv;
	TBool secondary = payload[0] == ESecPin2 || payload[0] == ESecPuk2;
	TBool validSelector = unblock || payload[0] == ESecPin || payload[0] == ESecPin2;
	if (!validSelector || (secondary && message == ESecCodeStateReq)) {
		data.Append(ESecUnknownCause);
		data.Append(0);
		IsiRouter::Reply(aRequest, failure, data);
		return;
	}
	if (secondary)
		__e32_atomic_store_rel32(&Pin2Session, 0);
	TPtrC8 code(payload + offset, KSecCodeSize);
	TInt size = code.Locate(0);
	TPtrC8 replacement;
	TInt newSize = 0;
	if (unblock || command == ESimChangeChv) {
		replacement.Set(code.Ptr() + KSecCodeSize, KSecCodeSize);
		newSize = replacement.Locate(0);
	}
	TSimChv chv = secondary ? ESimChv2 : ESimChv1;
	const TSimPinStatus& pin = secondary ? iCard.iPin2 : iCard.iPin1;
	TInt r = KErrArgument;
	if (size >= 0 && newSize >= 0)
		r = iCard.ExecutePinCommand(chv, command, code.Left(size), replacement.Left(newSize));
	if (r != KErrNone) {
		if (iCard.iResult != KErrNone) {
			data.Append(iCard.iResult == KErrNotFound ? ESecNoSim : ESecInvalidSim);
		} else if (r == KErrNotReady || r == KErrNotSupported) {
			data.Append(iCard.iPinRequired ? SecurityState() : ESecUnknownCause);
		} else if (r == KErrArgument || r == KErrAccessDenied || r == KErrLocked) {
			if ((secondary && r == KErrLocked) || (!unblock && !pin.iAttempts)) {
				data.Append(ESecBlocked);
			} else if (secondary || message == ESecChangeReq) {
				data.Append(r == KErrArgument ? ESecInvalidCode : ESecIncorrectCode);
			} else {
				data.Append(unblock ? SecurityState() : ESecPinRequired);
			}
		} else {
			iCard.Close(r == KErrNotFound ? KErrCorrupt : r);
			data.Append(ESecInvalidSim);
		}
		data.Append(unblock ? pin.iUnblockAttempts : pin.iAttempts);
		SimCheckHistory();
		IsiRouter::Reply(aRequest, failure, data);
		return;
	}
	if (secondary || message != ESecVerifyReq) {
		data.Append(message == ESecCodeStateReq && iCard.iPinEnabled ? 1 : 0);
		data.Append(0);
		TIsiCommit commit = secondary && command == ESimVerifyChv ? CommitPin2 : NULL;
		IsiRouter::Reply(aRequest, success, data, commit);
		return;
	}
	SimCheckHistory();
	data.FillZ(2);
	IsiRouter::Reply(aRequest, success, data);
	data.FillZ(6);
	data[0] = ESecStartupOk;
	data[1] = SimPreviouslyUsed() ? ESecSimOwned : ESecSimNotOwned;
	IsiRouter::Indicate(KResourceSecurity, ESecStateInd, data);
	IndicateReady(iResetLocked ? EIsiNewSession : EIsiOncePerSubscription);
	iResetLocked = EFalse;
	iSms.iToolkit.Resume();
}

void DSimServer::ReadField(const TUint8* aData, TDes8& aReply) {
	_LIT8(KGsmPath, "\x3f\x00\x7f\x20");
	aReply.FillZ(6);
	aReply[0] = ESimReadField;
	aReply[1] = ESimInvalidFile;
	if (aData[1] || aData[4] || aData[5] || (aData[12] && aData[12] != 0xFF) ||
		TPtrC8(aData + 6, KGsmPath().Length()) != KGsmPath) {
		return;
	}

	TUint16 id = (aData[10] << 8) | aData[11];
	const TDesC8* file;
	switch (id) {
		case EAdministrativeData:
			file = &iCard.iAdministrativeData;
			break;
		case ELanguagePreference:
			file = &iCard.iLanguages;
			break;
		case ECustomerServiceProfile:
			file = &iCard.iCsp;
			break;
		case EServiceTable:
			file = &iCard.iServices;
			break;
		case ECellBroadcastDownload:
			file = &iCard.iCbmid;
			break;
		case EOperatorName:
			file = &iCard.iOns;
			break;
		case EServiceProvider:
			file = &iCard.iSpn;
			break;
		default:
			return;
	}
	if (iCard.IsFileMissing(id))
		return;

	aReply[1] = ESimDataNotAvailable;
	TInt offset = (aData[14] << 8) | aData[15];
	if (!file->Length() || offset > file->Length())
		return;
	TInt requested = (aData[2] << 8) | aData[3];
	TInt length = Min(requested, file->Length() - offset);
	if (length > KIsiMaxFieldSize)
		return;

	aReply[1] = ESimOk;
	aReply[5] = length;
	aReply.Append(file->Mid(offset, length));
}

static void AppendPbBlock(TDes8& aReply, TSimPbBlock aType, TInt aSize) {
	TInt start = aReply.Length();
	aReply.SetLength(start + aSize);
	memclr(&aReply[start], aSize);
	aReply[start] = aType >> 8;
	aReply[start + 1] = aType & 0xFF;
	aReply[start + 2] = aSize >> 8;
	aReply[start + 3] = aSize & 0xFF;
	++aReply[1];
}

static void WritePbLimits(TDes8& aReply, TInt aOffset, const TSimContactLimits& aLimits) {
	aReply[aOffset] = aLimits.iCount;
	aReply[aOffset + 1] = aLimits.iNameLength;
	aReply[aOffset + 2] = aLimits.iDigits + 1;
}

TSimStatus DSimServer::PhonebookConfig(TUint8 aPhase, TDes8& aReply) {
	if (aPhase == EPbPhase1) {
		AppendPbBlock(aReply, EPbConfig1, 8);
		return ESimOk;
	}
	if (aPhase == EPbPhase2) {
		TSimContactLimits adn;
		TSimContactLimits fdn;
		TInt r = adn.Read(iCard, EAdn);
		if (r == KErrNone)
			r = fdn.Read(iCard, EFdn);
		if (r != KErrNone)
			return r == KErrCorrupt ? ESimInvalidFile : ESimNotReady;
		if (adn.iCount) {
			AppendPbBlock(aReply, EPbAdnConfig, 8);
			WritePbLimits(aReply, 6, adn);
		}
		if (fdn.iCount) {
			TInt start = aReply.Length();
			AppendPbBlock(aReply, EPbFdnConfig, 8);
			WritePbLimits(aReply, start + 4, fdn);
		}
		return aReply[1] ? ESimOk : ESimDataNotAvailable;
	}
	if (aPhase == EPbPhase3) {
		TSimContactLimits own;
		TInt r = own.Read(iCard, EMsisdn);
		if (r != KErrNone)
			return r == KErrCorrupt ? ESimInvalidFile : ESimNotReady;
		AppendPbBlock(aReply, EPbConfig3, 24);
		if (own.iCount)
			WritePbLimits(aReply, 13, own);
		return ESimOk;
	}
	return ESimDataNotAvailable;
}

static void ReplyPhonebook(const TIsiFrame& aRequest, TDes8& aData, TSimStatus aStatus) {
	AppendPbBlock(aData, EPbStatus, 8);
	aData[aData.Length() - 4] = aStatus;
	IsiRouter::Reply(aRequest, ESimPbResp, aData);
	aData.FillZ();
}

static void WritePbText(TDes8& aData, TInt aOffset, const TUint16* aText, TInt aLength) {
	for (TInt i = 0; i < aLength; ++i) {
		aData[aOffset++] = aText[i] >> 8;
		aData[aOffset++] = aText[i] & 0xFF;
	}
}

void DSimServer::SearchDfc(TAny* aServer) {
	DSimServer* server = static_cast<DSimServer*>(aServer);
	TInt index = server->iNextRecord;
	server->iNextRecord = 0;
	if (IsiRouter::IsAttached(server->iSearch)) {
		if (server->iSearch.iData[EIsiData] == ESimPbWrite) {
			if (server->iAdnUpdate.IsPending()) {
				TInt r = KErrAccessDenied;
				if (server->iSearch.iData[EIsiData + 3] != EPbFdn || AuthorizeFdn(server->iSearch, ETrue))
					r = server->iAdnUpdate.Continue(server->iCard, index);
				server->FinishUpdate(server->iSearch, index, r, EFalse);
			} else {
				server->UpdateContact(server->iSearch, index);
			}
		} else {
			server->ReadContact(server->iSearch, index, ETrue);
		}
	}
	if (!server->iNextRecord) {
		server->iAdnUpdate.Reset();
		memclr(server->iSearch.iData, server->iSearch.iLength);
	}
}

void DSimServer::ContinueSearch(const TIsiFrame& aRequest, TInt aIndex) {
	if (&aRequest != &iSearch) {
		iSearch.iSenderSession = aRequest.iSenderSession;
		iSearch.iLength = aRequest.iLength;
		memcpy(iSearch.iData, aRequest.iData, iSearch.iLength);
	}
	iNextRecord = aIndex;
	iSearchDfc.Enque();
}

static TBool ReadPbText(const TDesC8& aData, TUint16* aText, TInt aLength) {
	for (TInt i = 0; i < aLength; ++i) {
		TUint16 ch = (aData[2 * i] << 8) | aData[2 * i + 1];
		if (!ch || ch >= 0xFFFE || (ch >= 0xD800 && ch <= 0xDFFF))
			return EFalse;
		aText[i] = ch;
	}
	return !aData[2 * aLength] && !aData[2 * aLength + 1];
}

static TBool DecodePbWrite(const TDesC8& aPayload, TSimFile& aBook, TSimContact& aContact) {
	TInt size = (aPayload[4] << 8) | aPayload[5];
	if (size < 8 || (aPayload.Length() != size + 2 && aPayload.Length() != size + 6))
		return EFalse;
	TBool deleting = aPayload[3] == EPbDelete || aPayload[3] == EPbDeleteAll;
	TUint8 book = deleting ? aPayload[7] : aPayload[3];
	if (book != EPbAdn && book != EPbFdn)
		return EFalse;
	aBook = book == EPbFdn ? EFdn : EAdn;
	if (deleting) {
		if (size != 8 || aPayload[6])
			return EFalse;
		if (aPayload[3] == EPbDeleteAll) {
			for (TInt i = 8; i < aPayload.Length(); ++i) {
				if (aPayload[i])
					return EFalse;
			}
		}
		return ETrue;
	}
	if (!aPayload[8] || !aPayload[9])
		return EFalse;
	TInt name = aPayload[8];
	TInt number = aPayload[9];
	if (name > KAdnMaxName + 1 || number > KAdnMaxNumber + 1)
		return EFalse;
	if (size != ((8 + 2 * (name + number) + 3) & ~3))
		return EFalse;
	aContact.iNameLength = name - 1;
	aContact.iNumberLength = number - 1;
	return ReadPbText(aPayload.Mid(10), aContact.iName, name - 1) &&
		ReadPbText(aPayload.Mid(10 + 2 * name), aContact.iNumber, number - 1);
}

void DSimServer::UpdateContact(const TIsiFrame& aRequest, TInt aIndex) {
	TPtrC8 payload(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize);
	TBuf8<18> data;
	data.Append(ESimPbWrite);
	data.Append(0);
	TSimContact contact;
	TSimFile book;
	if (!DecodePbWrite(payload, book, contact)) {
		ReplyPhonebook(aRequest, data, ESimUpdateImpossible);
		return;
	}
	TSimAdnOperation operation;
	if (payload[3] == EPbDeleteAll) {
		operation = EAdnClear;
	} else if (payload[3] == EPbDelete) {
		aIndex = (payload[8] << 8) | payload[9];
		if (!aIndex || aIndex == 0xFFFF) {
			ReplyPhonebook(aRequest, data, ESimOk);
			return;
		}
		operation = EAdnDelete;
	} else {
		TInt location = (payload[6] << 8) | payload[7];
		if (!location || location == 0xFFFE) {
			operation = EAdnCreate;
		} else {
			operation = EAdnReplace;
			aIndex = location;
		}
	}
	if (book == EFdn && !AuthorizeFdn(aRequest, ETrue)) {
		ReplyPhonebook(aRequest, data, ESimUpdateImpossible);
		return;
	}
	TInt count = iCard.SelectRecords(book);
	if (count < 0) {
		ReplyPhonebook(aRequest, data, count == KErrNotFound ? ESimDataNotAvailable : ESimNotReady);
		return;
	}
	if (aIndex < 1 || aIndex > count) {
		ReplyPhonebook(aRequest, data, ESimInvalidLocation);
		return;
	}
	if (!IsiRouter::IsAttached(aRequest))
		return;
	TInt r = iAdnUpdate.Start(iCard, book, aIndex, operation, contact);
	if (aIndex < count && ((operation == EAdnCreate && r == KErrAlreadyExists) ||
		(operation == EAdnClear && r == KErrNone))) {
		iAdnUpdate.Reset();
		ContinueSearch(aRequest, aIndex + 1);
		return;
	}
	FinishUpdate(aRequest, aIndex, r, operation == EAdnDelete || operation == EAdnClear);
}

void DSimServer::FinishUpdate(const TIsiFrame& aRequest, TInt aIndex, TInt aResult, TBool aDelete) {
	if (aResult == KRequestPending) {
		ContinueSearch(aRequest, aIndex);
		return;
	}
	iAdnUpdate.Reset();
	TBuf8<18> data;
	data.Append(ESimPbWrite);
	data.Append(0);
	if (aResult == KErrNone && !aDelete) {
		AppendPbBlock(data, EPbLocation, 8);
		data[7] = aRequest.iData[EIsiData + 3];
		data[9] = aIndex;
	}
	TSimStatus failure = iCard.iResult == KErrNone ? ESimUpdateImpossible : ESimNotReady;
	ReplyPhonebook(aRequest, data, aResult == KErrNone ? ESimOk : failure);
}

void DSimServer::ReadContact(const TIsiFrame& aRequest, TInt aIndex, TBool aSearch) {
	TBuf8<24 + 2 * (KAdnMaxName + KAdnMaxNumber)> data;
	data.Append(ESimPbRead);
	data.Append(0);
	const TUint8* payload = aRequest.iData + EIsiData;
	TInt book = (payload[6] << 8) | payload[7];
	TSimFile file = book == EPbAdn ? EAdn : (book == EPbFdn ? EFdn : EMsisdn);
	TInt count = iCard.SelectRecords(file);
	if (count < 0) {
		ReplyPhonebook(aRequest, data, count == KErrNotFound ? ESimDataNotAvailable : ESimNotReady);
		return;
	}
	if (aIndex < 1 || aIndex > count) {
		ReplyPhonebook(aRequest, data, aSearch ? ESimEndOfBook : ESimInvalidLocation);
		return;
	}

	TSimContact contact;
	TInt r = contact.Read(iCard, file, aIndex);
	if (r == KErrNone) {
		TInt name = contact.iNameLength + 1;
		TInt number = contact.iNumberLength + 1;
		AppendPbBlock(data, static_cast<TSimPbBlock>(book), (8 + 2 * (name + number) + 3) & ~3);
		data[7] = aIndex;
		data[8] = name;
		data[9] = number;
		WritePbText(data, 10, contact.iName, contact.iNameLength);
		WritePbText(data, 10 + 2 * name, contact.iNumber, contact.iNumberLength);
		ReplyPhonebook(aRequest, data, ESimOk);
	} else if (r != KErrNotFound && r != KErrCorrupt && r != KErrOverflow) {
		ReplyPhonebook(aRequest, data, ESimNotReady);
	} else if (aSearch) {
		if (aIndex == count) {
			ReplyPhonebook(aRequest, data, ESimEndOfBook);
		} else {
			ContinueSearch(aRequest, aIndex + 1);
		}
	} else {
		ReplyPhonebook(aRequest, data, r == KErrNotFound ? ESimDataNotAvailable : ESimInvalidFile);
	}
	memclr(&contact, sizeof(contact));
}

static TBool IsContactRead(const TDesC8& aPayload) {
	if (aPayload.Length() < 18 || aPayload[1] != 2 || aPayload[2])
		return EFalse;
	if (aPayload[3] != EPbLocation && aPayload[3] != EPbSearch)
		return EFalse;
	TInt book = (aPayload[6] << 8) | aPayload[7];
	if (book != EPbAdn && book != EPbFdn && book != EPbMsisdn)
		return EFalse;
	if (aPayload[4] || aPayload[5] != 8)
		return EFalse;
	if (aPayload[10] || aPayload[11] != EPbInfo || aPayload[12])
		return EFalse;
	TInt size = (6 + 2 * aPayload[14] + 3) & ~3;
	if (!aPayload[14] || aPayload[13] != size || aPayload.Length() < 10 + size)
		return EFalse;
	return aPayload[16] == aPayload[6] && aPayload[17] == aPayload[7];
}

TSimStatus DSimServer::UpdateFdnStatus(const TIsiFrame& aRequest, const TDesC8& aPayload) {
	if (aPayload.Length() != 10 && aPayload.Length() != 14)
		return ESimUpdateImpossible;
	if (aPayload[4] || aPayload[5] != 8 || aPayload[7] || aPayload[8] || aPayload[9])
		return ESimUpdateImpossible;
	if (aPayload[6] != ESimFdnEnabled && aPayload[6] != ESimFdnDisabled)
		return ESimUpdateImpossible;
	if (!AuthorizeFdn(aRequest, EFalse))
		return ESimUpdateImpossible;
	if (iNextRecord)
		return ESimNotReady;
	return iCard.SetFdnEnabled(aPayload[6] == ESimFdnEnabled) == KErrNone ? ESimOk : ESimUpdateImpossible;
}

void DSimServer::HandlePhonebook(const TIsiFrame& aRequest) {
	TPtrC8 payload(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize);
	_LIT8(KFdnQuery, "\x0f\x01\x00\xe4\x00\x08\x01\x00\x00\xdf");
	TBool fdnQuery = (payload.Length() == 10 || payload.Length() == 14) && payload.Left(10) == KFdnQuery;
	if (payload.Length() < 6 || payload[2] || (payload[0] != ESimPbWrite && payload[4]) ||
		(payload[0] == ESimPbRead ? !fdnQuery && !IsContactRead(payload) : payload[1] != 1)) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TBuf8<64> data;
	data.Append(payload[0]);
	data.Append(0);
	TSimStatus status;
	if (iCard.iResult != KErrNone) {
		status = iCard.iResult == KErrNotFound ? ESimDisconnected : ESimRejected;
	} else if (iCard.iPinRequired) {
		status = PinStatus();
	} else if (payload[0] == ESimPbWrite && payload[3] == EPbFdnStatus) {
		status = UpdateFdnStatus(aRequest, payload);
	} else if (payload[0] == ESimPbWrite) {
		if (!iNextRecord) {
			UpdateContact(aRequest, 1);
			return;
		}
		status = ESimNotReady;
	} else if (fdnQuery) {
		TBool enabled;
		TInt r = iCard.FdnStatus(enabled);
		if (r == KErrNone) {
			AppendPbBlock(data, EPbFdnStatus, 8);
			data[6] = enabled ? ESimFdnEnabled : ESimFdnDisabled;
			status = ESimOk;
		} else {
			status = r == KErrNotSupported ? ESimDataNotAvailable : ESimNotReady;
		}
	} else if (payload[0] == ESimPbRead) {
		TInt index = (payload[8] << 8) | payload[9];
		TBool search = payload[3] == EPbSearch;
		if (search)
			index = index == 0xFFFF ? 1 : index + 1;
		if (!search || !iNextRecord) {
			ReadContact(aRequest, index, search);
			return;
		}
		status = ESimNotReady;
	} else if (payload[0] == ESimPbConfig && payload[5] == 4) {
		status = PhonebookConfig(payload[3], data);
	} else if (payload[0] == ESimPbSelect && payload[3] == EPbSelection && payload[5] == 8 &&
		payload.Length() >= 10 && payload[6] == 1 && payload[7] == 1) {
		status = ESimOk;
	} else {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	ReplyPhonebook(aRequest, data, status);
}

TInt DSimServer::WriteSms(TUint8 aIndex, const TDesC8& aRecord, TBool& aRecovered) {
	TBuf8<9> imsi(iCard.iImsi);
	TInt r = iCard.UpdateSms(aIndex, aRecord);
	if (iCard.iResult != KErrNone && imsi.Length() && !iSms.iToolkit.AwaitingReset()) {
		ResetCard(EFalse);
		aRecovered = ETrue;
		if (iCard.iResult == KErrNone && !iCard.iPinRequired && iCard.iImsi == imsi && iCard.SmsMatches(aIndex, aRecord))
			r = KErrNone;
		iRecovery.Cancel();
	}
	imsi.FillZ();
	return r;
}

TInt DSimServer::UpdateSms(const TIsiFrame& aRequest, TDes8& aRecord, TBool& aRecovered) {
	TPtrC8 payload(aRequest.iData + EIsiData, aRequest.iLength - KIsiHeaderSize);
	TUint8 index = payload[1];
	if (payload[0] == ESimSmsWrite) {
		if (payload[5] != 1 || !DecodeIsiSms(payload[2], payload.Mid(6), aRecord))
			return KErrCorrupt;
	} else if (payload[0] == ESimSmsSetStatus) {
		if (payload[5])
			return KErrCorrupt;
		if (iCard.SmsCapacity() < 0)
			return KErrNotSupported;
		TInt r = iCard.ReadRecord(index, aRecord);
		if (r != KErrNone)
			return r;
		aRecord[0] = payload[2];
	} else {
		TInt count = iCard.SmsCapacity();
		if (count < 0)
			return count;
		TInt last = index ? index : count;
		for (TInt slot = index ? index : 1; slot <= last; ++slot) {
			if (!IsiRouter::IsAttached(aRequest))
				return KErrCancel;
			TInt r = iCard.ReadSms(slot, aRecord);
			if (r == KErrNotFound)
				continue;
			if (r != KErrNone)
				return r;
			if (!(aRecord[0] & 1))
				continue;
			aRecord.Fill(0xFF, KSimSmsSize);
			aRecord[0] = 0;
			if (index)
				return WriteSms(index, aRecord, aRecovered);
			r = iCard.UpdateSms(slot, aRecord);
			if (r != KErrNone)
				return r;
		}
		return KErrNone;
	}
	return WriteSms(index, aRecord, aRecovered);
}

void DSimServer::HandleSms(const TIsiFrame& aRequest) {
	const TUint8* payload = aRequest.iData + EIsiData;
	TInt length = aRequest.iLength - KIsiHeaderSize;
	if (length < 2 || payload[0] < ESimSmsInfo || payload[0] > ESimSmsSetStatus) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TInt expected = payload[0] == ESimSmsSetStatus ? 6 : 2;
	if (payload[0] == ESimSmsWrite ? length < 6 : length != expected) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}

	TBuf8<KIsiSmsMaxSize> data;
	TBool recovered = EFalse;
	TBool update = payload[0] >= ESimSmsWrite;
	if (update && !IsiRouter::IsAttached(aRequest))
		return;
	data.FillZ(update ? 2 : 6);
	data[0] = payload[0];
	if (iCard.iResult != KErrNone) {
		data[1] = iCard.iResult == KErrNotFound ? ESimDisconnected : ESimRejected;
	} else if (iCard.iPinRequired) {
		data[1] = PinStatus();
	} else if (update) {
		TBuf8<KSimSmsSize> record;
		TInt r = UpdateSms(aRequest, record, recovered);
		record.FillZ();
		if (r == KErrNone) {
			data[1] = ESimOk;
		} else if (r == KErrArgument) {
			data[1] = ESimInvalidLocation;
		} else if (r == KErrCorrupt) {
			data[1] = ESimInvalidFile;
		} else if (r == KErrNotSupported) {
			data[1] = ESimSmsStoreUnavailable;
		} else {
			data[1] = ESimNotOk;
		}
	} else if (payload[0] == ESimSmsInfo) {
		TInt count = iCard.SmsCapacity();
		if (count > 0) {
			data[1] = ESimOk;
			data[2] = count;
		} else {
			data[1] = ESimSmsStoreUnavailable;
		}
	} else {
		TBuf8<KSimSmsSize> record;
		TInt r = iCard.ReadSms(payload[1], record);
		data[2] = payload[1];
		if (r == KErrArgument) {
			data[1] = ESimInvalidLocation;
		} else if (r == KErrNotFound) {
			data[1] = ESimSmsSlotEmpty;
		} else if (r != KErrNone) {
			data[1] = r == KErrNotSupported ? ESimSmsStoreUnavailable : ESimNotOk;
		} else if (!(record[0] & 7) || record[1] == 0xFF) {
			data[1] = ESimSmsSlotEmpty;
			data[3] = record[0];
		} else if (AppendIsiSms(record, data)) {
			data[1] = ESimOk;
			data[3] = record[0];
			data[5] = 1;
		} else {
			data[1] = ESimInvalidFile;
		}
		record.FillZ();
	}
	IsiRouter::Reply(aRequest, ESimSmsResp, data);
	data.FillZ();
	if (recovered)
		ResumeCard();
}

static TSimStatus ServiceStatus(const TSimCard& aCard, TUint8 aSelector) {
	static const TUint8 KSstService[] = {
		0, 1, EAdnService, 15, 4, 0, 6, 7, 9, 10, 11, 19, 32, 0, ESmspService, 13,
		14, 0, 16, 17, 18, 21, 22, 23, 24, 0, 26, 27, 0, EProactiveSimService, 30, 31,
		33, 34, 35, 36, EMoSmsControlService, 0, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49
	};
	TInt service;
	switch (aSelector) {
		case 0x25:
		case 0x34:
		case 0x37:
			return ESimOk;
		case 0x0D:
		case 0x32:
		case 0x33:
		case 0x35:
		case 0x36:
		case 0x38:
			return ESimServiceUnavailable;
		case 0x71:
			service = 5;
			break;
		case 0x72:
			service = EFdnService;
			break;
		case 0x73:
			service = 25;
			break;
		case 0x74:
			service = 28;
			break;
		default:
			if (aSelector >= sizeof(KSstService) || !KSstService[aSelector])
				return ESimUnknownService;
			service = KSstService[aSelector];
	}
	return aCard.ServiceActive(service) ? ESimOk : ESimServiceUnavailable;
}

static void AppendServiceTable(const TSimCard& aCard, TDes8& aReply) {
	static const TUint8 KSstService[] = {
		0, EAdnService, EFdnService, 4, 5, 6, 7, 0, 9, 10, 11, ESmspService, 13, 14, 15, 16,
		17, 18, 19, 0, 21, 22, 24, 23, 26, 25, 27, 28
	};
	TBuf8<12> table;
	table.FillZ(12);
	table[0] = 3;
	for (TUint i = 1; i < sizeof(KSstService); ++i) {
		if (aCard.ServiceActive(KSstService[i]))
			table[i / 4] |= 3 << (2 * (i % 4));
	}
	aReply.Append(ESimOk);
	aReply.Append(table);
}

static TSimStatus UpdateCphsFlags(TSimCard& aCard, TSimService aService, const TUint8* aData) {
	TBool waiting = aService == ESimWriteFlags;
	TSimCphsBlock block = waiting ? ESimVoiceMessageWaiting : ESimCallForwarding;
	if (aData[1] != 1 || ((aData[2] << 8) | aData[3]) != block || aData[4] || aData[5] != 12)
		return ESimInvalidFile;
	TInt r = aCard.UpdateCphsFlags(waiting ? EVoiceMessageWaiting : ECallForwarding, TPtrC8(aData + 10, 4));
	if (r == KErrNone)
		return ESimOk;
	return r == KErrArgument ? ESimInvalidFile : ESimNotOk;
}

static void AppendIdentity(TDes8& aReply, const TDesC8& aIdentity, TInt aSize) {
	aReply.Append(aIdentity.Length() ? ESimOk : ESimDataNotAvailable);
	aReply.Append(aIdentity);
	while (aReply.Length() < aSize)
		aReply.Append(0);
}

static void AppendCphsFlags(TDes8& aReply, TSimCphsBlock aBlock, const TDesC8& aFile) {
	TUint8 service = aReply[0];
	aReply.FillZ(aFile.Length() ? 14 : 6);
	aReply[0] = service;
	if (!aFile.Length()) {
		aReply[1] = ESimNotOk;
		return;
	}
	aReply[1] = ESimOk;
	aReply[5] = 1;
	aReply[6] = aBlock >> 8;
	aReply[7] = aBlock & 0xFF;
	aReply[9] = 12;
	aReply[10] = ESimOk;
	aReply.Append(aFile[0] & 0x0F);
	aReply.Append(aFile[0] >> 4);
	TUint8 faxData = aFile.Length() == 2 ? aFile[1] : 0;
	aReply.Append(faxData & 0x0F);
	aReply.Append(faxData >> 4);
}

static void AppendSimName(const TDesC8& aName, TInt aUnits, TDes8& aData) {
	TSimAlpha alpha;
	if (alpha.DecodeName(aName) != KErrNone || !alpha.iNameLength)
		return;
	aData[1] = ESimOk;
	TInt length = Min(alpha.iNameLength, aUnits - 1);
	for (TInt i = 0; i < length; ++i) {
		aData.Append(alpha.iName[i] >> 8);
		aData.Append(alpha.iName[i] & 0xFF);
	}
	while (aData.Length() < 2 + 2 * aUnits)
		aData.Append(0);
}

static void ReadOperatorName(const TDesC8& aOns, TDes8& aData) {
	TInt length = 0;
	while (length < aOns.Length() && aOns[length] < 0x80)
		++length;
	for (TInt i = length; i < aOns.Length(); ++i) {
		if (aOns[i] != 0xFF)
			return;
	}
	AppendSimName(aOns.Left(length), 25, aData);
}

void DSimServer::IndicateCardState() {
	iResetLocked = iCard.iResult == KErrNone && iCard.iPinRequired;
	if (iCard.iResult == KErrNone && !iResetLocked) {
		IndicateReady(EIsiNewSession);
	} else {
		TBuf8<6> state;
		state.FillZ(6);
		TSecurityCause cause = SecurityState();
		if (cause == ESecPinRequired) {
			state[0] = ESecCodeRequired;
			state[1] = ESecPin;
		} else {
			state[0] = cause;
			state[1] = SimPreviouslyUsed() ? ESecSimOwned : ESecSimNotOwned;
		}
		IsiRouter::Indicate(KResourceSecurity, ESecStateInd, state);
	}
}

void SimToolkitRouteReleased() {
	TheSimServer->iRouteReleased.Enque();
}

void DSimServer::ResumeRecovery(TAny* aServer) {
	DSimServer* server = static_cast<DSimServer*>(aServer);
	if (server->iRecoveryDeferred)
		Recover(server);
}

void DSimServer::Recover(TAny* aServer) {
	DSimServer* server = static_cast<DSimServer*>(aServer);
	if (server->iSms.iToolkit.AwaitingReset()) {
		server->iRecoveryDeferred = ETrue;
		return;
	}
	server->ResetCard(EFalse);
	server->ResumeCard();
}

void DSimServer::ResumeCard() {
	IndicateCardState();
	if (iCard.iResult == KErrNone && !iCard.iPinRequired) {
		iSms.iToolkit.Resume();
		if (iCard.iResult != KErrNone) {
			iRecovery.Cancel();
			IndicateCardState();
		}
	}
}

void DSimServer::ResetCard(TBool aToolkit) {
	iRecovery.Cancel();
	iRecoveryDeferred = EFalse;
	if (iNextRecord) {
		iSearchDfc.Cancel();
		iNextRecord = 0;
		iAdnUpdate.Reset();
		TBuf8<10> reply;
		reply.Append(iSearch.iData[EIsiData]);
		reply.Append(0);
		ReplyPhonebook(iSearch, reply, ESimNotReady);
		memclr(iSearch.iData, iSearch.iLength);
	}
	__e32_atomic_store_rel32(&Pin2Session, 0);
	Pin2ForDirectory = EFalse;
	iCard.Close();
	iCard.Open(&iRecovery);
	iSms.iToolkit.FinishReset(aToolkit && iCard.iResult == KErrNone);
}

void DSimServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiResource] == KResourceSecurity) {
		HandleSecurity(aRequest);
		return;
	}
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt length = aRequest.iLength - KIsiHeaderSize;
	if (message == ESimRefreshReq) {
		if (!iSms.iToolkit.MatchesRefresh(aRequest)) {
			IsiRouter::NotIdentified(aRequest);
			return;
		}
		TBool reset = aRequest.iData[EIsiData] == 4;
		if (reset)
			ResetCard(ETrue);
		TBuf8<2> data;
		data.Append(aRequest.iData[EIsiData]);
		data.Append(iCard.iResult == KErrNone ? ESimOk : ESimNotReady);
		IsiRouter::Reply(aRequest, ESimRefreshResp, data);
		if (reset)
			IndicateCardState();
		return;
	}
	if (message == ESimSmsReq) {
		HandleSms(aRequest);
		return;
	}
	const TUint8* payload = aRequest.iData + EIsiData;
	if (message == ESimRegistrationReq) {
		TUint8 service = length ? payload[0] : ESimNoService;
		TSimStatus status = ESimUnknownService;
		if (length >= 2) {
			if (service == ESimRegister || service == ESimUnregister) {
				status = ESimNotOk;
			} else if (service >= ESimRefreshAllowed && service <= ESimRefreshFailed) {
				status = ESimOk;
			}
		}
		TBuf8<2> data;
		data.Append(service);
		data.Append(status);
		IsiRouter::Reply(aRequest, ESimRegistrationResp, data);
		return;
	}
	TBool provider = message == ESimProviderReq && length == 2 && !payload[1] &&
		(payload[0] == ESimProviderName || payload[0] == ESimProviderDisplay);
	TBool operatorName = message == ESimOperatorReq && length == 2 && payload[0] == ESimOperatorName && !payload[1];
	TBool homeZone = message == ESimHomeZoneReq &&
		((length == 2 && payload[0] == ESimHomeZoneParameters && !payload[1]) ||
		(length == 3 && payload[0] == ESimHomeZoneCache));
	if (provider || operatorName || homeZone) {
		TBuf8<52> data;
		data.Append(payload[0]);
		data.Append(ESimDataNotAvailable);
		if (iCard.iResult != KErrNone) {
			data[1] = iCard.iResult == KErrNotFound ? ESimDisconnected : ESimRejected;
		} else if (iCard.iPinRequired) {
			data[1] = PinStatus();
		} else if (operatorName) {
			ReadOperatorName(iCard.iOns, data);
		} else if (payload[0] == ESimProviderName) {
			const TDesC8& spn = iCard.iSpn;
			if (spn.Length() == 17 && spn[1] != 0 && spn[1] != 0xFF)
				AppendSimName(spn.Mid(1), 17, data);
			if (data[1] == ESimOk) {
				data.Append(spn[0] & 1);
				data.Append(iCard.ServiceActive(ESpdiService) ? (spn[0] >> 1) & 1 : 1);
			} else {
				while (data.Length() < 38)
					data.Append(0);
			}
		}
		TSimMessage response = provider ? ESimProviderResp : ESimHomeZoneResp;
		IsiRouter::Reply(aRequest, operatorName ? ESimOperatorResp : response, data);
		return;
	}
	if (message == ESimPbInfoReq && (length == 1 || length == 2) &&
		(payload[0] == ESimAdnInfo || payload[0] == ESimFdnInfo)) {
		TBuf8<10> data;
		data.FillZ(10);
		data[0] = payload[0];
		if (iCard.iResult != KErrNone) {
			data[1] = iCard.iResult == KErrNotFound ? ESimDisconnected : ESimRejected;
		} else if (iCard.iPinRequired) {
			data[1] = PinStatus();
		} else {
			TSimContactLimits limits;
			TInt r = limits.Read(iCard, payload[0] == ESimAdnInfo ? EAdn : EFdn);
			if (r != KErrNone) {
				data[1] = ESimNotReady;
			} else if (!limits.iCount) {
				data[1] = ESimDataNotAvailable;
			} else {
				data[1] = ESimOk;
				data[7] = limits.iDigits + 1;
			}
		}
		IsiRouter::Reply(aRequest, ESimPbInfoResp, data);
		return;
	}
	if (message == ESimServiceReq && (length == 1 || length == 2)) {
		TBuf8<14> data;
		data.Append(payload[0]);
		if (iCard.iResult != KErrNone) {
			data.Append(iCard.iResult == KErrNotFound ? ESimDisconnected : ESimRejected);
		} else if (iCard.iPinRequired) {
			data.Append(PinStatus());
		} else if (payload[0] == ESimServiceTable) {
			AppendServiceTable(iCard, data);
		} else {
			data.Append(ServiceStatus(iCard, payload[0]));
		}
		IsiRouter::Reply(aRequest, ESimServiceResp, data);
		return;
	}
	if (message == ESimPbReq) {
		HandlePhonebook(aRequest);
		return;
	}
	for (TInt i = 0; i < KSimRequestCount; ++i) {
		const TSimRequest& entry = KSimRequests[i];
		if (message != entry.iRequest || length != entry.iLength || payload[0] != entry.iService)
			continue;

		TBuf8<6 + KIsiMaxFieldSize> data;
		data.Append(entry.iService);
		if (entry.iService == ESimWriteDynamicFlags) {
			if (!IsiRouter::IsAttached(aRequest))
				return;
			TInt r = KErrNotReady;
			if (iCard.iResult == KErrNone && !iCard.iPinRequired && !payload[1] && payload[2] <= 1 &&
				payload[3] == 1 && !payload[4] && !payload[5]) {
				r = iCard.SetPrimaryLine(payload[2] != 0);
			}
			data.Append(r == KErrNone ? ESimOk : ESimNotReady);
		} else if (iCard.iResult != KErrNone) {
			data.Append(iCard.iResult == KErrNotFound ? ESimDisconnected : ESimRejected);
		} else if (message == ESimStatusReq) {
			data.Append(ESimOk);
			if (entry.iService == ESimCardStatus) {
				_LIT8(KPresent, "\x01\x00\x00\x00");
				data.Append(KPresent);
			}
		} else if (message == ESimCompareImsiReq) {
			data.Append(SimSubscriberUnchanged() ? ESimImsiEqual : ESimImsiNotEqual);
		} else if (iCard.iPinRequired) {
			data.Append(PinStatus());
		} else if (message == ESimPinStatusReq) {
			data.Append(ESimNoPinRequired);
		} else if (message == ESimReadHplmnReq) {
			AppendIdentity(data, iCard.iHplmn, 6);
		} else if (message == ESimReadImsiReq) {
			AppendIdentity(data, iCard.iImsi, 11);
		} else if ((message == ESimFlagsReq && entry.iService == ESimWriteFlags) ||
			(message == ESimIndicatorsReq && entry.iService == ESimWriteIndicators)) {
			if (!IsiRouter::IsAttached(aRequest))
				return;
			data.Append(UpdateCphsFlags(iCard, entry.iService, payload));
		} else if (message == ESimFlagsReq) {
			AppendCphsFlags(data, ESimVoiceMessageWaiting, iCard.iVoiceMessageWaiting);
		} else if (message == ESimIndicatorsReq) {
			AppendCphsFlags(data, ESimCallForwarding, iCard.iCallForwarding);
		} else if (message == ESimCipherIndicatorReq && iCard.iAdministrativeData.Length() >= 3) {
			data.Append((iCard.iAdministrativeData[2] & 1) ? ESimCipherIndicatorEnabled : ESimCipherIndicatorDisabled);
		} else if (message == ESimReadCspReq) {
			data.Append(ESimOk);
			if (!AppendIsiCsp(iCard.iCsp, data))
				data[1] = ESimDataNotAvailable;
		} else if (message == ESimDynamicFlagsReq && iCard.iDynamicFlags.Length()) {
			data.FillZ(6);
			data[0] = entry.iService;
			data[1] = ESimOk;
			data[2] = iCard.iDynamicFlags[0] & 1;
		} else if (message == ESimReadFieldReq) {
			ReadField(payload, data);
		} else {
			data.Append(ESimDataNotAvailable);
		}
		if (!IsiRouter::Reply(aRequest, entry.iResponse, data))
			return;
		if (entry.iService == ESimCardStatus && iCard.iResult == KErrNone && !iCard.iPinRequired)
			IndicateReady();
		return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt SimStart() {
	TheSimServer = new DSimServer;
	if (TheSimServer == NULL)
		return KErrNoMemory;
	TheSimServer->iCard.Open(&TheSimServer->iRecovery);
	Kern::Printf("SIM: open %d pin %d", TheSimServer->iCard.iResult, TheSimServer->iCard.iPinRequired);
	IsiRouter::Register(KResourceSim, TheSimServer);
	IsiRouter::Register(KResourceSat, &TheSimServer->iSms.iToolkit);
	IsiRouter::Register(KResourceSms, &TheSimServer->iSms);
	IsiRouter::Register(KResourceSecurity, TheSimServer);
	return InstallSimHistory();
}
