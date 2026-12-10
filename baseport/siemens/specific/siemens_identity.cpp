#include <kernel/kernel.h>
#include <platform.h>
#include <pmb8876.h>
#include <pmb8876_assp.h>
#include <identity.h>

// Siemens phones keep the IMEI in the user part of the flash's protection register 1 (OTP), as the firmware reads it:
// the first 14 digits as BCD with the low nibble first, then 0xFF; the 15th digit is the Luhn check digit. The
// register's address is in the CFI primary extended query table. The commands run in the flash bank the ROM runs
// from, so they go through the RAM command routine of the ASSP.
const TUint32 KFlashBase = 0xA0000000;
const TInt KFlashWindow = 0x1000;
const TUint16 KCmdReadIdentifier = 0x90;
const TUint16 KCmdQueryCfi = 0x98;
const TInt KCfiWords = 0x140;
const TInt KCfiPriAddress = 0x15;
const TInt KPriProtectionFields = 0xE;
const TInt KPriProtectionField1Address = 0x13;
const TInt KImeiStoredDigits = 14;
const TInt KImeiDigits = 15;
const TInt KProtectionRegisterWords = 5;

static void ReadWords(TLinAddr aAddress, TUint16 aCommand, TUint16* aWords, TInt aCount) {
	TNorCommand command;
	command.iAddress = reinterpret_cast<volatile TUint16*>(aAddress);
	command.iData = aWords;
	command.iWords = aCount;
	command.iSetup = aCommand;
	command.iConfirm = 0;
	command.iBusCon = &EBU_BUSCON(0);
	Pmb8876Assp::RunNorCommand(command);
}

// The word address of protection register 1, or 0 when the flash reports none
static TInt ProtectionRegister1(TLinAddr aBase) {
	TUint16 cfi[KCfiWords];
	ReadWords(aBase, KCmdQueryCfi, cfi, KCfiWords);
	TInt pri = (cfi[KCfiPriAddress] & 0xFF) | ((cfi[KCfiPriAddress + 1] & 0xFF) << 8);
	if (pri == 0 || pri + KPriProtectionField1Address + 4 > KCfiWords || (cfi[pri + KPriProtectionFields] & 0xFF) < 2)
		return 0;
	TInt address = 0;
	for (TInt i = 3; i >= 0; --i)
		address = (address << 8) | (cfi[pri + KPriProtectionField1Address + i] & 0xFF);
	return address;
}

static TInt LuhnCheckDigit(const TDesC8& aDigits) {
	TInt sum = 0;
	for (TInt i = 0; i < aDigits.Length(); ++i) {
		TInt digit = aDigits[i] - '0';
		if (i & 1)
			digit = digit * 2 > 9 ? digit * 2 - 9 : digit * 2;
		sum += digit;
	}
	return (10 - sum % 10) % 10;
}

EXPORT_C TInt DeviceIdentity::GetImei(TDes8& aImei) {
	DPlatChunkHw* chunk;
	NKern::ThreadEnterCS();
	TInt r = DPlatChunkHw::New(chunk, KFlashBase, KFlashWindow, EMapAttrSupRw | EMapAttrFullyBlocking);
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		return r;
	TLinAddr base = chunk->LinearAddress();
	TInt reg = ProtectionRegister1(base);
	TUint16 words[KProtectionRegisterWords];
	if (reg != 0 && reg * 2 + sizeof(words) <= KFlashWindow)
		ReadWords(base + reg * 2, KCmdReadIdentifier, words, KProtectionRegisterWords);
	NKern::ThreadEnterCS();
	chunk->Close(NULL);
	NKern::ThreadLeaveCS();
	if (reg == 0 || reg * 2 + sizeof(words) > KFlashWindow)
		return KErrNotFound;

	const TUint8* bcd = reinterpret_cast<const TUint8*>(&words[1]);
	aImei.Zero();
	for (TInt i = 0; i < KImeiStoredDigits; ++i) {
		TInt digit = (i & 1) ? bcd[i / 2] >> 4 : bcd[i / 2] & 0xF;
		if (digit > 9)
			return KErrNotFound;
		aImei.Append('0' + digit);
	}
	aImei.Append('0' + LuhnCheckDigit(aImei));
	return aImei.Length() == KImeiDigits ? KErrNone : KErrCorrupt;
}
