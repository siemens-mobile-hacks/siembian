#include "isi.h"
#include "simcard.h"

const TUint8 KResourceSim = 0x09;
const TUint8 KResourceSecurity = 0x08;

enum TSimMessage {
	ESimReadImsiReq = 0x1D,
	ESimReadImsiResp = 0x1E,
	ESimReadFlagsReq = 0x2B,
	ESimReadFlagsResp = 0x2C,
	ESimReadIndicatorsReq = 0x2D,
	ESimReadIndicatorsResp = 0x2E,
	ESimReadTableReq = 0x31,
	ESimReadTableResp = 0x32,
	ESimCompareImsiReq = 0x3B,
	ESimCompareImsiResp = 0x3C,
	ESimReadFieldReq = 0xBA,
	ESimReadFieldResp = 0xBB,
	ESimStatusReq = 0xC0,
	ESimStatusResp = 0xC1,
	ESimInd = 0xEF
};

enum TSimService {
	ESimCardStatus = 0x00,
	ESimPin = 0x01,
	ESimFlags = 0x02,
	ESimIndicators = 0x04,
	ESimImsi = 0x2D,
	ESimServiceTable = 0x3B,
	ESimReadField = 0x64,
	ESimNoService = 0xFA
};

enum TSecurityMessage {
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
	ESimPinBlocked = 0x22,
	ESimDataNotAvailable = 0x24,
	ESimImsiNotEqual = 0x2B,
	ESimInvalidFile = 0x45
};

enum TSecurityCause {
	ESecPinRequired = 0x02,
	ESecPukRequired = 0x03,
	ESecStartupOk = 0x05,
	ESecBlocked = 0x08,
	ESecStateInactive = 0x13,
	ESecInvalidSim = 0x1E
};

const TUint8 KSecPin = 2;
const TInt KSecCodeSize = 11;

struct TSimRequest {
	TSimMessage iRequest;
	TSimService iService;
	TInt iLength;
	TSimMessage iResponse;
};

const TSimRequest KSimRequests[] = {
	{ESimStatusReq, ESimCardStatus, 2, ESimStatusResp},
	{ESimStatusReq, ESimPin, 2, ESimStatusResp},
	{ESimCompareImsiReq, ESimNoService, 2, ESimCompareImsiResp},
	{ESimReadTableReq, ESimServiceTable, 3, ESimReadTableResp},
	{ESimReadFlagsReq, ESimFlags, 2, ESimReadFlagsResp},
	{ESimReadIndicatorsReq, ESimIndicators, 2, ESimReadIndicatorsResp},
	{ESimReadImsiReq, ESimImsi, 2, ESimReadImsiResp},
	{ESimReadFieldReq, ESimReadField, 16, ESimReadFieldResp}
};
const TInt KSimRequestCount = sizeof(KSimRequests) / sizeof(KSimRequests[0]);

class DSimServer : public DBase, public MIsiServer {
public:
	virtual void HandleRequest(const TIsiFrame& aRequest);
	TSimCard iCard;
	TInt iResult;
private:
	void HandleSecurity(const TIsiFrame& aRequest);
	void ReadField(const TUint8* aData, TDes8& aReply);
	TSecurityCause SecurityState() const;
};

static DSimServer* TheSimServer;

TBool SimIsPresent() {
	return TheSimServer && TheSimServer->iResult == KErrNone;
}

TBool SimAccessAllowed(TUint8 aResource, TUint8 aMessage) {
	if (aResource == KResourceSim && aMessage == ESimReadImsiReq)
		return Kern::CurrentThreadHasCapability(ECapabilityReadDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Read SIM identity"));
	if (aResource == KResourceSecurity && aMessage == ESecVerifyReq)
		return Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Verify SIM PIN"));
	return ETrue;
}

static void IndicateReady() {
	_LIT8(KReady, "\x0d\x0b\x08\x00\x00");
	IsiRouter::Indicate(KResourceSim, ESimInd, KReady);
}

TSecurityCause DSimServer::SecurityState() const {
	if (iResult != KErrNone && iResult != KErrNotFound)
		return ESecInvalidSim;
	if (iResult == KErrNone && iCard.iPinRequired)
		return iCard.iAttempts ? ESecPinRequired : ESecPukRequired;
	return ESecStartupOk;
}

void DSimServer::HandleSecurity(const TIsiFrame& aRequest) {
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt length = aRequest.iLength - KIsiHeaderSize;
	TBuf8<6> data;
	if (message == ESecStateReq && length == 2) {
		data.Append(SecurityState());
		data.Append(ESecStateInactive);
		IsiRouter::Reply(aRequest, ESecStateResp, data);
		return;
	}
	if (message != ESecVerifyReq || length != 1 + 2 * KSecCodeSize || aRequest.iData[EIsiData] != KSecPin) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TPtrC8 field(aRequest.iData + EIsiData + 1, KSecCodeSize);
	TInt size = field.Locate(0);
	if (SecurityState() != ESecPinRequired || size < 0) {
		IsiRouter::NotIdentified(aRequest);
		return;
	}
	TInt r = iCard.VerifyPin(field.Left(size));
	if (r != KErrNone) {
		if (iCard.iPinRequired && (r == KErrArgument || r == KErrAccessDenied || r == KErrLocked)) {
			data.Append(iCard.iAttempts ? ESecPinRequired : ESecBlocked);
		} else {
			iCard.Close();
			iResult = r == KErrNotFound ? KErrCorrupt : r;
			data.Append(ESecInvalidSim);
		}
		data.Append(iCard.iAttempts);
		IsiRouter::Reply(aRequest, ESecVerifyFail, data);
		return;
	}
	data.FillZ(2);
	IsiRouter::Reply(aRequest, ESecVerifyOk, data);
	data.FillZ(6);
	data[0] = ESecStartupOk;
	data[1] = ESecStateInactive;
	IsiRouter::Indicate(KResourceSecurity, ESecStateInd, data);
	IndicateReady();
}

void DSimServer::ReadField(const TUint8* aData, TDes8& aReply) {
	_LIT8(KGsmPath, "\x00\xff\xff\x00\x00\x3f\x00\x7f\x20");
	if (TPtrC8(aData + 1, KGsmPath().Length()) != KGsmPath || aData[12] || aData[13] || aData[14] || aData[15]) {
		aReply.Append(ESimInvalidFile);
		return;
	}

	const TDesC8* file;
	switch ((aData[10] << 8) | aData[11]) {
		case ELanguagePreference:
			file = &iCard.iLanguages;
			break;
		case EServiceTable:
			file = &iCard.iServices;
			break;
		case EServiceProvider:
			file = &iCard.iSpn;
			break;
		default:
			aReply.Append(ESimInvalidFile);
			return;
	}
	if (!file->Length()) {
		aReply.Append(ESimDataNotAvailable);
		return;
	}
	aReply.Append(ESimOk);
	aReply.Append(0);
	aReply.Append(0);
	aReply.Append(0);
	aReply.Append(file->Length());
	aReply.Append(*file);
}

void DSimServer::HandleRequest(const TIsiFrame& aRequest) {
	if (aRequest.iData[EIsiResource] == KResourceSecurity) {
		HandleSecurity(aRequest);
		return;
	}
	TUint8 message = aRequest.iData[EIsiMessage];
	TInt length = aRequest.iLength - KIsiHeaderSize;
	const TUint8* payload = aRequest.iData + EIsiData;
	for (TInt i = 0; i < KSimRequestCount; ++i) {
		const TSimRequest& entry = KSimRequests[i];
		if (message != entry.iRequest || length != entry.iLength || payload[0] != entry.iService)
			continue;

		TBuf8<38> data;
		data.Append(entry.iService);
		if (iResult != KErrNone) {
			data.Append(iResult == KErrNotFound ? ESimDisconnected : ESimRejected);
		} else if (message == ESimStatusReq) {
			data.Append(ESimOk);
			if (entry.iService == ESimCardStatus) {
				_LIT8(KPresent, "\x01\x00\x00\x00");
				data.Append(KPresent);
			}
		} else if (message == ESimCompareImsiReq) {
			data.Append(ESimImsiNotEqual);
		} else if (iCard.iPinRequired) {
			data.Append(iCard.iAttempts ? ESimVerifyRequired : ESimPinBlocked);
		} else if (message == ESimReadImsiReq) {
			data.Append(ESimOk);
			data.Append(iCard.iImsi);
		} else if (message == ESimReadFieldReq) {
			ReadField(payload, data);
		} else {
			data.Append(ESimDataNotAvailable);
		}
		IsiRouter::Reply(aRequest, entry.iResponse, data);
		if (entry.iService == ESimCardStatus && iResult == KErrNone && !iCard.iPinRequired)
			IndicateReady();
		return;
	}
	IsiRouter::NotIdentified(aRequest);
}

TInt SimStart() {
	TheSimServer = new DSimServer;
	if (TheSimServer == NULL)
		return KErrNoMemory;
	TheSimServer->iResult = TheSimServer->iCard.Open();
	Kern::Printf("SIM: open %d pin %d", TheSimServer->iResult, TheSimServer->iCard.iPinRequired);
	IsiRouter::Register(KResourceSim, TheSimServer);
	IsiRouter::Register(KResourceSecurity, TheSimServer);
	return KErrNone;
}
