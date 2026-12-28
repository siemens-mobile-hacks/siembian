#include <kernel/kernel.h>
#include <pmb8876_nor.h>
#include <siemens_board.h>
#include <identity.h>

// Siemens phones keep the IMEI in the OTP of the flash, after the lock word of protection register 1, as the firmware
// reads it: the first 14 digits as BCD with the low nibble first, then 0xFF; the 15th digit is the Luhn check digit
const TInt KImeiStoredDigits = 14;
const TInt KImeiDigits = 15;
const TInt KImeiOtpOffset = 20;
const TInt KImeiOtpSize = 8;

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
	TUint8 bcd[KImeiOtpSize];
	TInt r = Pmb8876Nor::ReadOtp(Pmb8876Assp::BootData().iFlash[0].iBase, KImeiOtpOffset, bcd, sizeof(bcd));
	if (r != KErrNone)
		return r;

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
