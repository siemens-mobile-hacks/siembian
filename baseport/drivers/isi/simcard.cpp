#include "simcard.h"
#include "simidentity.h"
#include <sim_transport.h>

enum TSimInstruction {
	ESimInvalidate = 0x04,
	ESimRehabilitate = 0x44,
	ESimTerminalProfile = 0x10,
	ESimFetch = 0x12,
	ESimTerminalResponse = 0x14,
	ESimEnvelope = 0xC2,
	ESimSelect = 0xA4,
	ESimGetResponse = 0xC0,
	ESimReadBinary = 0xB0,
	ESimReadRecord = 0xB2,
	ESimUpdateBinary = 0xD6,
	ESimUpdateRecord = 0xDC
};

enum TCphsFlag {
	ECphsInactive = 0x05,
	ECphsActive = 0x0A
};

const TUint8 KSimClass = 0xA0;
const TInt KSimSuccess = 0x9000;
const TInt KSimProactive = 0x9100;
const TInt KSimResponseAvailable = 0x9F00;
const TInt KSimFileNotFound = 0x9404;
const TInt KSimChvFailed = 0x9804;
const TInt KSimChvBlocked = 0x9840;
const TUint8 KFileValid = 0x01;
const TUint8 KAccessWhenInvalidated = 0x04;
const TUint8 KChvDisabled = 0x80;

static TUint16 ReadWord(const TDesC8& aData, TInt aOffset) {
	return (aData[aOffset] << 8) | aData[aOffset + 1];
}

TInt TSimCard::Command(TUint8 aIns, TUint8 aP1, TUint8 aP2, const TDesC8& aSend, TDes8& aReceive) {
	if (!iPowered)
		return KErrNotReady;
	TSimCommandHeader header = { KSimClass, aIns, aP1, aP2 };
	TInt sw = SimTransport::Exchange(header, aSend, aReceive);
	if (sw < 0) {
		if (iRecovery)
			iRecovery->Enque();
		Close(sw == KErrNotFound ? KErrCorrupt : sw);
		return sw;
	}
	if ((sw & 0xFF00) != KSimProactive)
		return sw;
	iFetchLength = sw & 0xFF;
	if (!iFetchLength)
		iFetchLength = 256;
	return KSimSuccess;
}

TInt TSimCard::SendToolkit(TUint8 aIns, const TDesC8& aData) {
	if (!iPowered || iPinRequired)
		return KErrNotReady;
	if (!aData.Length())
		return KErrArgument;
	if (aIns != ESimTerminalResponse && !ServiceActive(EProactiveSimService))
		return KErrNotSupported;
	TPtr8 response(NULL, 0);
	TInt sw = Command(aIns, 0, 0, aData, response);
	if (sw < 0)
		return sw;
	return sw == KSimSuccess ? KErrNone : KErrGeneral;
}

TInt TSimCard::TerminalProfile(const TDesC8& aProfile) {
	return SendToolkit(ESimTerminalProfile, aProfile);
}

TInt TSimCard::Fetch(TDes8& aCommand) {
	aCommand.Zero();
	if (!iPowered || iPinRequired || !iFetchLength)
		return KErrNotReady;
	if (aCommand.MaxLength() < iFetchLength)
		return KErrOverflow;
	aCommand.SetLength(iFetchLength);
	iFetchLength = 0;
	TInt sw = Command(ESimFetch, 0, 0, KNullDesC8, aCommand);
	if (sw != KSimSuccess) {
		iFetchLength = aCommand.Length();
		aCommand.Zero();
		return sw < 0 ? sw : KErrGeneral;
	}
	return KErrNone;
}

TInt TSimCard::TerminalResponse(const TDesC8& aResponse) {
	return SendToolkit(ESimTerminalResponse, aResponse);
}

TInt TSimCard::MenuSelection(TUint8 aItem, TBool aHelp) {
	if (!aItem)
		return KErrArgument;
	_LIT8(KSelection, "\xd3\x07\x82\x02\x01\x81\x90\x01");
	TBuf8<11> data(KSelection);
	data.Append(aItem);
	if (aHelp) {
		data[1] += 2;
		data.Append(0x15);
		data.Append(0);
	}
	return SendToolkit(ESimEnvelope, data);
}

TInt TSimCard::Select(TUint16 aId, TDes8& aInfo) {
	iRecordFile = 0;
	TBuf8<2> id;
	id.Append(aId >> 8);
	id.Append(aId & 0xFF);
	aInfo.Zero();
	TInt sw = Command(ESimSelect, 0, 0, id, aInfo);
	if (sw < 0)
		return sw;
	if (sw == KSimFileNotFound)
		return KErrNotFound;
	TInt length = sw & 0xFF;
	if ((sw & 0xFF00) != KSimResponseAvailable || length < 7 || length > aInfo.MaxLength())
		return KErrCorrupt;
	aInfo.SetLength(length);
	sw = Command(ESimGetResponse, 0, 0, KNullDesC8, aInfo);
	if (sw < 0)
		return sw;
	if (sw != KSimSuccess || ReadWord(aInfo, 4) != aId)
		return KErrCorrupt;
	return KErrNone;
}

TBool TSimCard::IsFileMissing(TUint16 aId) const {
	TUint8 index = aId & 0xFF;
	return (iMissingFiles[index / 8] & (1 << (index % 8))) != 0;
}

TInt TSimCard::ReadFile(TUint16 aId, TDes8& aData) {
	TBuf8<256> info;
	TInt r = Select(aId, info);
	TUint8 index = aId & 0xFF;
	TUint8 mask = 1 << (index % 8);
	if (r == KErrNotFound)
		iMissingFiles[index / 8] |= mask;
	else
		iMissingFiles[index / 8] &= ~mask;
	if (r != KErrNone)
		return r;
	if (info.Length() < 15 || info[6] != 4 || info[13] != 0)
		return KErrNotSupported;
	if (aId == EImsi && !(info[11] & KFileValid))
		return KErrLocked;
	TInt size = ReadWord(info, 2);
	if (!size || size > aData.MaxLength())
		return KErrOverflow;
	aData.SetLength(size);
	TInt sw = Command(ESimReadBinary, 0, 0, KNullDesC8, aData);
	if (sw == KSimSuccess)
		return KErrNone;
	aData.Zero();
	return sw < 0 ? sw : KErrAccessDenied;
}

TInt TSimCard::ReadOptionalFile(TUint16 aId, TDes8& aData) {
	aData.Zero();
	TInt r = ReadFile(aId, aData);
	if (r == KErrNotFound || r == KErrAccessDenied || r == KErrNotSupported || r == KErrOverflow)
		return KErrNone;
	return r;
}

TBool TSimCard::ServiceActive(TInt aService) const {
	if (aService < 1 || aService > 4 * iServices.Length())
		return EFalse;
	TInt shift = 2 * ((aService - 1) % 4);
	return ((iServices[(aService - 1) / 4] >> shift) & 3) == 3;
}

TInt TSimCard::FdnStatus(TBool& aEnabled) {
	if (!ServiceActive(EFdnService))
		return KErrNotSupported;
	if (!ServiceActive(EAdnService)) {
		aEnabled = ETrue;
		return KErrNone;
	}
	return SelectAdnForFdn(aEnabled);
}

TInt TSimCard::SelectAdnForFdn(TBool& aEnabled) {
	TBuf8<256> info;
	TInt r = SelectTelecomFile(EAdn, info);
	if (r != KErrNone)
		return r;
	aEnabled = !(info[11] & KFileValid);
	return KErrNone;
}

TInt TSimCard::SetFdnEnabled(TBool aEnabled) {
	if (!iPowered || iPinRequired)
		return KErrNotReady;
	if (!ServiceActive(EAdnService) || !ServiceActive(EFdnService))
		return KErrNotSupported;
	TBool enabled;
	TInt r = SelectAdnForFdn(enabled);
	if (r != KErrNone || enabled == aEnabled)
		return r;

	TPtr8 response(NULL, 0);
	TInt sw = Command(aEnabled ? ESimInvalidate : ESimRehabilitate, 0, 0, KNullDesC8, response);
	if (sw != KSimSuccess)
		return sw < 0 ? sw : KErrAccessDenied;
	r = SelectAdnForFdn(enabled);
	if (r != KErrNone)
		return r;
	return enabled == aEnabled ? KErrNone : KErrCorrupt;
}

TInt TSimCard::SelectTelecomFile(TSimFile aFile, TDes8& aInfo) {
	TInt r = Select(EDedicatedTelecom, aInfo);
	if (r == KErrNone)
		r = Select(aFile, aInfo);
	if (r != KErrNone)
		return r;
	if (aInfo.Length() < 15 || aInfo[6] != 4)
		return KErrCorrupt;
	return KErrNone;
}

TInt TSimCard::SelectRecords(TSimFile aFile) {
	if (!iPowered || iPinRequired)
		return KErrNotReady;
	if (aFile == EAdn && !ServiceActive(EAdnService))
		return KErrNotFound;
	if (aFile == EFdn && !ServiceActive(EFdnService))
		return KErrNotFound;
	if (iRecordFile == aFile)
		return iRecordCount;

	TBuf8<256> info;
	TInt r = SelectTelecomFile(aFile, info);
	if (r != KErrNone)
		return r;
	TInt structure = aFile == ELnd ? 3 : 1;
	if (aFile == EAdn && !(info[11] & (KFileValid | KAccessWhenInvalidated)))
		return KErrNotFound;
	if (info[13] != structure)
		return KErrNotSupported;
	TInt size = ReadWord(info, 2);
	TInt length = info[14];
	if (!size || !length || size % length || size / length > 254)
		return KErrCorrupt;
	iRecordFile = aFile;
	iRecordSize = length;
	iRecordCount = size / length;
	return iRecordCount;
}

TInt TSimCard::ReadRecord(TInt aIndex, TDes8& aRecord) {
	aRecord.Zero();
	if (!iRecordFile)
		return KErrNotReady;
	if (aIndex < 1 || aIndex > iRecordCount)
		return KErrArgument;
	if (aRecord.MaxLength() < iRecordSize)
		return KErrOverflow;
	aRecord.SetLength(iRecordSize);
	TInt sw = Command(ESimReadRecord, aIndex, 4, KNullDesC8, aRecord);
	if (sw == KSimSuccess)
		return KErrNone;
	aRecord.FillZ();
	aRecord.Zero();
	memclr(iEmptySms, sizeof(iEmptySms));
	iRecordFile = 0;
	return sw < 0 ? sw : KErrAccessDenied;
}

TInt TSimCard::UpdateRecord(TInt aIndex, const TDesC8& aRecord) {
	if (!iRecordFile)
		return KErrNotReady;
	if (aIndex < 1 || aIndex > iRecordCount || aRecord.Length() != iRecordSize)
		return KErrArgument;
	TPtr8 response(NULL, 0);
	TInt sw = Command(ESimUpdateRecord, aIndex, 4, aRecord, response);
	if (sw != KSimSuccess) {
		memclr(iEmptySms, sizeof(iEmptySms));
		iRecordFile = 0;
		return sw < 0 ? sw : KErrAccessDenied;
	}
	return KErrNone;
}

TInt TSimCard::SmsCapacity() {
	TInt count = SelectRecords(ESms);
	if (count == KErrNotFound)
		return KErrNotSupported;
	if (count > 0 && iRecordSize != KSimSmsSize)
		return KErrNotSupported;
	return count;
}

TInt TSimCard::ReadSms(TUint8 aIndex, TDes8& aRecord) {
	aRecord.Zero();
	TInt count = SmsCapacity();
	if (count < 0)
		return KErrNotSupported;
	if (!aIndex || aIndex > count)
		return KErrArgument;
	if (aRecord.MaxLength() < KSimSmsSize)
		return KErrOverflow;

	TUint8& empty = iEmptySms[(aIndex - 1) / 8];
	TUint8 mask = 1 << ((aIndex - 1) % 8);
	if (empty & mask)
		return KErrNotFound;
	TInt r = ReadRecord(aIndex, aRecord);
	if (r != KErrNone)
		return r;
	if (aRecord[0])
		return KErrNone;
	empty |= mask;
	aRecord.FillZ();
	return KErrNotFound;
}

TBool TSimCard::SmsMatches(TUint8 aIndex, const TDesC8& aRecord) {
	if (SmsCapacity() < aIndex)
		return EFalse;
	TBuf8<KSimSmsSize> stored;
	TBool matches = ReadRecord(aIndex, stored) == KErrNone && stored == aRecord;
	stored.FillZ();
	return matches;
}

TInt TSimCard::UpdateSms(TUint8 aIndex, const TDesC8& aRecord) {
	TInt count = SmsCapacity();
	if (count < 0)
		return count;
	if (!aIndex || aIndex > count || aRecord.Length() != KSimSmsSize)
		return KErrArgument;

	TUint8& empty = iEmptySms[(aIndex - 1) / 8];
	TUint8 mask = 1 << ((aIndex - 1) % 8);
	empty &= ~mask;
	TInt r = UpdateRecord(aIndex, aRecord);
	if (r != KErrNone)
		return r;
	if (!aRecord[0])
		empty |= mask;
	return KErrNone;
}

TInt TSimCard::UpdateCphsFlags(TSimFile aFile, const TDesC8& aFlags) {
	if (!iPowered || iPinRequired)
		return KErrNotReady;
	if ((aFile != EVoiceMessageWaiting && aFile != ECallForwarding) || aFlags.Length() != 4)
		return KErrArgument;
	TDes8& current = aFile == EVoiceMessageWaiting ? iVoiceMessageWaiting : iCallForwarding;
	if (!current.Length())
		return KErrNotFound;

	TBuf8<2> updated(current);
	for (TInt i = 0; i < 2 * current.Length(); ++i) {
		TUint8 flag = aFlags[i];
		TInt shift = (i & 1) * 4;
		TInt offset = i / 2;
		if (flag == ((current[offset] >> shift) & 0x0F))
			continue;
		if (flag != ECphsInactive && flag != ECphsActive)
			return KErrArgument;
		updated[offset] = (updated[offset] & ~(0x0F << shift)) | (flag << shift);
	}
	if (updated == current)
		return KErrNone;

	TBuf8<256> info;
	TInt r = Select(EDedicatedGsm, info);
	return r == KErrNone ? UpdateBinary(aFile, updated, current) : r;
}

TInt TSimCard::SetPrimaryLine(TBool aPrimary) {
	if (!iPowered || iPinRequired)
		return KErrNotReady;
	if (!iDynamicFlags.Length())
		return KErrNotFound;

	TBuf8<1> updated(iDynamicFlags);
	updated[0] = (updated[0] & 0xFE) | (aPrimary ? 1 : 0);
	if (updated == iDynamicFlags)
		return KErrNone;

	TBuf8<256> info;
	TInt r = Select(EDedicatedOrange, info);
	if (r != KErrNone)
		return r;
	r = UpdateBinary(EDynamicFlags, updated, iDynamicFlags);
	TInt restore = Select(EDedicatedGsm, info);
	return restore == KErrNone ? r : restore;
}

TInt TSimCard::UpdateBinary(TSimFile aFile, const TDesC8& aUpdated, TDes8& aCurrent) {
	TBuf8<256> info;
	TInt r = Select(aFile, info);
	if (r != KErrNone)
		return r;
	if (info.Length() < 15 || info[6] != 4 || info[13] != 0 || ReadWord(info, 2) != aUpdated.Length())
		return KErrCorrupt;
	TPtr8 response(NULL, 0);
	TInt sw = Command(ESimUpdateBinary, 0, 0, aUpdated, response);
	if (sw != KSimSuccess) {
		if (sw < 0)
			aCurrent.Zero();
		return sw < 0 ? sw : KErrAccessDenied;
	}
	aCurrent.Copy(aUpdated);
	return KErrNone;
}

TInt TSimCard::ReadDynamicFlags() {
	TBuf8<256> info;
	iDynamicFlags.Zero();
	TInt r = Select(EDedicatedOrange, info);
	if (r == KErrNotFound)
		return KErrNone;
	if (r != KErrNone)
		return r;

	r = ReadOptionalFile(EDynamicFlags, iDynamicFlags);
	TInt restore = Select(EDedicatedGsm, info);
	return restore == KErrNone ? r : restore;
}

TInt TSimCard::RefreshFiles() {
	if (!iPowered || iPinRequired)
		return KErrNotReady;
	ClearFiles();
	TBuf8<256> info;
	TInt r = Select(EMasterFile, info);
	if (r == KErrNone)
		r = Select(EDedicatedGsm, info);
	if (r == KErrNone)
		r = ReadOptionalFile(EEmergencyCodes, iEmergencyCodes);
	if (r == KErrNone)
		r = ReadFiles();
	if (r != KErrNone && iPowered) {
		ClearFiles();
		iResult = r == KErrNotFound ? KErrCorrupt : r;
		if (iRecovery)
			iRecovery->Enque();
	}
	return r;
}

TInt TSimCard::ReadFiles() {
	TInt r = ReadFile(EServiceTable, iServices);
	if (r != KErrNone)
		return r;
	r = ReadOptionalFile(EAdministrativeData, iAdministrativeData);
	if (r != KErrNone)
		return r;
	r = ReadFile(ELanguagePreference, iLanguages);
	if (r != KErrNone && r != KErrNotFound)
		return r;
	r = ReadOptionalFile(EServiceProvider, iSpn);
	if (r != KErrNone)
		return r;
	r = ReadOptionalFile(ECellBroadcastDownload, iCbmid);
	if (r != KErrNone)
		return r;
	if (iCbmid.Length() & 1)
		iCbmid.Zero();
	r = ReadOptionalFile(EVoiceMessageWaiting, iVoiceMessageWaiting);
	if (r != KErrNone)
		return r;
	r = ReadOptionalFile(ECallForwarding, iCallForwarding);
	if (r != KErrNone)
		return r;
	r = ReadOptionalFile(EOperatorName, iOns);
	if (r != KErrNone)
		return r;
	r = ReadOptionalFile(ECustomerServiceProfile, iCsp);
	if (r != KErrNone)
		return r;
	r = ReadDynamicFlags();
	if (r != KErrNone)
		return r;

	r = ReadFile(EImsi, iImsi);
	if (r == KErrLocked) {
		TBool enabled;
		r = FdnStatus(enabled);
		if (r != KErrNone || !enabled)
			return KErrAccessDenied;
		return KErrNone;
	}
	if (r != KErrNone)
		return r;
	return DecodeSimIdentity(iImsi, iAdministrativeData, iHplmn);
}

TInt TSimCard::Open(TDfc* aRecovery) {
	iRecovery = NULL;
	iFetchLength = 0;
	iResult = SimTransport::PowerOn();
	iPowered = iResult == KErrNone;
	if (iPowered) {
		iResult = SelectGsm();
		if (iResult == KErrNotFound)
			iResult = KErrCorrupt;
	}
	if (iResult != KErrNone)
		Close(iResult);
	if (iResult == KErrNone)
		iRecovery = aRecovery;
	return iResult;
}

void TSimCard::Close(TInt aResult) {
	iRecovery = NULL;
	iResult = aResult;
	if (iPowered)
		SimTransport::PowerOff();
	iPowered = EFalse;
	iFetchLength = 0;
	ClearFiles();
	iPinEnabled = EFalse;
	iPinRequired = EFalse;
	iPin1 = TSimPinStatus();
	iPin2 = TSimPinStatus();
}

void TSimCard::ClearFiles() {
	memclr(iMissingFiles, sizeof(iMissingFiles));
	iRecordFile = 0;
	iRecordCount = 0;
	iRecordSize = 0;
	memclr(iEmptySms, sizeof(iEmptySms));
	iImsi.Zero();
	iAdministrativeData.Zero();
	iHplmn.Zero();
	iEmergencyCodes.Zero();
	iServices.Zero();
	iVoiceMessageWaiting.Zero();
	iCallForwarding.Zero();
	iCsp.Zero();
	iLanguages.Zero();
	iSpn.Zero();
	iOns.Zero();
	iCbmid.Zero();
	iDynamicFlags.Zero();
}

static TSimPinStatus DecodePinStatus(const TDesC8& aInfo, TInt aOffset) {
	TSimPinStatus status = {};
	if (aInfo.Length() <= aOffset)
		return status;
	status.iInitialized = (aInfo[aOffset] & 0x80) != 0;
	status.iAttempts = aInfo[aOffset] & 15;
	status.iUnblockKnown = aInfo.Length() > aOffset + 1 && (aInfo[aOffset + 1] & 0x80);
	if (status.iUnblockKnown)
		status.iUnblockAttempts = aInfo[aOffset + 1] & 15;
	return status;
}

TInt TSimCard::SelectGsm() {
	TBuf8<256> info;
	TInt r = Select(EMasterFile, info);
	if (r == KErrNone)
		r = Select(EDedicatedGsm, info);
	if (r == KErrNone && (info.Length() < 19 || info[6] != 2))
		r = KErrCorrupt;
	if (r == KErrNone) {
		iPinEnabled = !(info[13] & KChvDisabled);
		iPinRequired = iPinEnabled;
		iPin1 = DecodePinStatus(info, 18);
		iPin2 = DecodePinStatus(info, 20);
		r = ReadOptionalFile(EEmergencyCodes, iEmergencyCodes);
		if (r == KErrNone && !iPinRequired)
			r = ReadFiles();
	}
	return r;
}

static TBool IsDecimalCode(const TDesC8& aCode) {
	for (TInt i = 0; i < aCode.Length(); ++i) {
		if (aCode[i] < '0' || aCode[i] > '9')
			return EFalse;
	}
	return ETrue;
}

TInt TSimCard::ExecutePinCommand(TSimChv aChv, TSimPinCommand aCommand, const TDesC8& aCode, const TDesC8& aNewPin) {
	TBool unblock = aCommand == ESimUnblockChv;
	TBool startup = aChv == ESimChv1 && (unblock || aCommand == ESimVerifyChv);
	if (!iPowered || startup != iPinRequired)
		return KErrNotReady;
	TSimPinStatus& pin = aChv == ESimChv1 ? iPin1 : iPin2;
	if (aChv == ESimChv2) {
		if (!pin.iInitialized || aCommand == ESimEnableChv || aCommand == ESimDisableChv)
			return KErrNotSupported;
	} else {
		if (iPinEnabled && aCommand == ESimEnableChv)
			return KErrNotSupported;
		if (!startup && !iPinEnabled && aCommand != ESimEnableChv)
			return KErrNotSupported;
	}
	if (unblock && (pin.iAttempts || !pin.iUnblockKnown))
		return KErrNotReady;
	TUint8& attempts = unblock ? pin.iUnblockAttempts : pin.iAttempts;
	if (!attempts)
		return KErrLocked;
	if (aCode.Length() < (unblock ? 8 : 4) || aCode.Length() > 8 || !IsDecimalCode(aCode))
		return KErrArgument;
	TBool replace = unblock || aCommand == ESimChangeChv;
	if (replace) {
		if (aNewPin.Length() < 4 || aNewPin.Length() > 8 || !IsDecimalCode(aNewPin))
			return KErrArgument;
	} else if (aNewPin.Length()) {
		return KErrArgument;
	}

	TBuf8<16> codes;
	codes.Fill(0xFF, replace ? 16 : 8);
	memcpy(&codes[0], aCode.Ptr(), aCode.Length());
	if (replace)
		memcpy(&codes[8], aNewPin.Ptr(), aNewPin.Length());
	TPtr8 empty(NULL, 0);
	TUint8 reference = unblock && aChv == ESimChv1 ? 0 : aChv;
	TInt sw = Command(aCommand, 0, reference, codes, empty);
	codes.FillZ();
	if (sw == KSimChvFailed || sw == KSimChvBlocked) {
		attempts = sw == KSimChvBlocked ? 0 : attempts - 1;
		if (aChv == ESimChv1)
			iPinRequired = iPinEnabled || !attempts;
		return attempts ? KErrAccessDenied : KErrLocked;
	}
	if (sw != KSimSuccess)
		return sw < 0 ? sw : KErrCorrupt;
	pin.iAttempts = 3;
	if (unblock)
		pin.iUnblockAttempts = 10;
	if (aChv == ESimChv2)
		return KErrNone;
	iPinEnabled = aCommand != ESimDisableChv;
	if (!startup)
		return KErrNone;
	iPinRequired = EFalse;
	return ReadFiles() == KErrNone ? KErrNone : KErrCorrupt;
}
