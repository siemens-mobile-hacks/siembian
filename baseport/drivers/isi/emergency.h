#ifndef __ISI_EMERGENCY_H__
#define __ISI_EMERGENCY_H__

static TInt MatchEmergencyNumbers(const TDesC8& aAddress, const TDesC8& aCodes) {
	TInt longest = 0;
	for (TInt i = 0; i + 3 <= aCodes.Length(); i += 3) {
		TInt digits = 0;
		TBool valid = ETrue;
		for (TInt j = 5; j >= 0; --j) {
			TUint8 digit = (aCodes[i + j / 2] >> ((j & 1) * 4)) & 0x0F;
			if (!digits && digit == 0x0F)
				continue;
			TInt pos = aAddress.Length() - 2 * (digits + 1);
			if (digit > 9 || pos < 0 || aAddress[pos] || aAddress[pos + 1] != '0' + digit) {
				valid = EFalse;
				break;
			}
			++digits;
		}
		if (valid && digits > longest)
			longest = digits;
	}
	return longest;
}

#endif
