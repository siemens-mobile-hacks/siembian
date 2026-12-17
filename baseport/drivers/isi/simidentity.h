#ifndef __SIMIDENTITY_H__
#define __SIMIDENTITY_H__

static TInt DecodeSimIdentity(const TDesC8& aImsi, const TDesC8& aAdmin, TDes8& aHplmn) {
	aHplmn.Zero();
	if (aImsi.Length() != 9 || aImsi[0] < 4 || aImsi[0] > 8)
		return KErrCorrupt;
	if ((aImsi[1] & 7) != 1)
		return KErrCorrupt;

	TInt digits = 2 * aImsi[0] - ((aImsi[1] & 8) ? 1 : 2);
	for (TInt i = 1; i <= 15; ++i) {
		TUint8 pair = aImsi[1 + i / 2];
		TUint8 value = (i & 1) ? pair >> 4 : pair & 0x0F;
		if (i <= digits ? value > 9 : value != 0x0F)
			return KErrCorrupt;
	}

	TInt mncLength = aAdmin.Length() >= 4 ? aAdmin[3] : 0;
	if (mncLength != 2 && mncLength != 3) {
		static const TUint16 KThreeDigitMncMcc[] = {
			302, 310, 311, 316, 334, 338, 342, 344, 346, 348, 708, 722, 732
		};
		TInt mcc = (aImsi[1] >> 4) * 100 + (aImsi[2] & 0x0F) * 10 + (aImsi[2] >> 4);
		mncLength = 2;
		for (TUint i = 0; i < sizeof(KThreeDigitMncMcc) / sizeof(KThreeDigitMncMcc[0]); ++i) {
			if (KThreeDigitMncMcc[i] == mcc && digits > 6) {
				mncLength = 3;
				break;
			}
		}
	}
	if (digits <= 3 + mncLength)
		return KErrCorrupt;

	TUint8 mnc3 = mncLength == 3 ? aImsi[4] & 0x0F : 0x0F;
	aHplmn.Append(((aImsi[2] & 0x0F) << 4) | (aImsi[1] >> 4));
	aHplmn.Append((mnc3 << 4) | (aImsi[2] >> 4));
	aHplmn.Append(aImsi[3]);
	return KErrNone;
}

#endif
