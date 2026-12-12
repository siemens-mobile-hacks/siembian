#include "simcard.h"

enum TSimInstruction {
	ESimSelect = 0xA4,
	ESimGetResponse = 0xC0,
	ESimReadBinary = 0xB0,
	ESimVerifyChv = 0x20
};

const TInt KSimSuccess = 0x9000;
const TInt KSimResponseAvailable = 0x9F00;
const TInt KSimFileNotFound = 0x9404;
const TInt KSimChvFailed = 0x9804;
const TInt KSimChvBlocked = 0x9840;
const TUint8 KChvDisabled = 0x80;

static TUint16 ReadWord(const TDesC8& aData, TInt aOffset) {
	return (aData[aOffset] << 8) | aData[aOffset + 1];
}

TInt TSimCard::Select(TUint16 aId, TDes8& aInfo) {
	TBuf8<2> id;
	id.Append(aId >> 8);
	id.Append(aId & 0xFF);
	aInfo.Zero();
	TInt sw = iSim->Command(ESimSelect, 0, 0, id, aInfo);
	if (sw < 0)
		return sw;
	if (sw == KSimFileNotFound)
		return KErrNotFound;
	TInt length = sw & 0xFF;
	if ((sw & 0xFF00) != KSimResponseAvailable || length < 7 || length > aInfo.MaxLength())
		return KErrCorrupt;
	aInfo.SetLength(length);
	sw = iSim->Command(ESimGetResponse, 0, 0, KNullDesC8, aInfo);
	if (sw < 0)
		return sw;
	if (sw != KSimSuccess || ReadWord(aInfo, 4) != aId)
		return KErrCorrupt;
	return KErrNone;
}

TInt TSimCard::ReadFile(TUint16 aId, TDes8& aData) {
	TBuf8<256> info;
	TInt r = Select(aId, info);
	if (r != KErrNone)
		return r;
	if (info.Length() < 15 || info[6] != 4 || info[13] != 0)
		return KErrNotSupported;
	TInt size = ReadWord(info, 2);
	if (!size || size > aData.MaxLength())
		return KErrOverflow;
	aData.SetLength(size);
	TInt sw = iSim->Command(ESimReadBinary, 0, 0, KNullDesC8, aData);
	if (sw == KSimSuccess)
		return KErrNone;
	aData.Zero();
	return sw < 0 ? sw : KErrAccessDenied;
}

TInt TSimCard::ReadFiles() {
	TInt r = ReadFile(EImsi, iImsi);
	if (r != KErrNone)
		return r;
	if (iImsi.Length() != iImsi.MaxLength() || !iImsi[0] || iImsi[0] > 8)
		return KErrCorrupt;
	r = ReadFile(EServiceTable, iServices);
	if (r != KErrNone)
		return r;
	r = ReadFile(ELanguagePreference, iLanguages);
	if (r != KErrNone && r != KErrNotFound)
		return r;
	r = ReadFile(EServiceProvider, iSpn);
	return r == KErrNotFound ? KErrNone : r;
}

TInt TSimCard::Open() {
	iSim = new DPmb8876Sim;
	if (!iSim)
		return KErrNoMemory;
	TInt r = iSim->Open();
	if (r == KErrNone) {
		r = SelectGsm();
		if (r == KErrNotFound)
			r = KErrCorrupt;
	}
	if (r != KErrNone)
		Close();
	return r;
}

void TSimCard::Close() {
	delete iSim;
	iSim = NULL;
	iPinRequired = EFalse;
	iAttempts = 0;
}

TInt TSimCard::SelectGsm() {
	TBuf8<256> info;
	TInt r = Select(EMasterFile, info);
	if (r == KErrNone)
		r = Select(EDedicatedGsm, info);
	if (r == KErrNone && (info.Length() < 19 || info[6] != 2))
		r = KErrCorrupt;
	if (r == KErrNone) {
		iPinRequired = !(info[13] & KChvDisabled);
		iAttempts = info[18] & 15;
		if (!iPinRequired)
			r = ReadFiles();
	}
	return r;
}

TInt TSimCard::VerifyPin(const TDesC8& aPin) {
	if (!iSim || !iPinRequired || !iAttempts)
		return KErrNotReady;
	if (aPin.Length() < 4 || aPin.Length() > 8)
		return KErrArgument;
	for (TInt i = 0; i < aPin.Length(); ++i) {
		if (aPin[i] < '0' || aPin[i] > '9')
			return KErrArgument;
	}
	TBuf8<8> pin;
	pin.Fill(0xFF, pin.MaxLength());
	memcpy(&pin[0], aPin.Ptr(), aPin.Length());
	TPtr8 empty(NULL, 0);
	TInt sw = iSim->Command(ESimVerifyChv, 0, 1, pin, empty);
	pin.FillZ();
	if (sw == KSimChvFailed) {
		--iAttempts;
		return KErrAccessDenied;
	}
	if (sw == KSimChvBlocked) {
		iAttempts = 0;
		return KErrLocked;
	}
	if (sw != KSimSuccess)
		return sw < 0 ? sw : KErrCorrupt;
	iPinRequired = EFalse;
	return ReadFiles();
}
