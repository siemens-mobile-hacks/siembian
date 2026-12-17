#include <e32debug.h>
#include "isc.h"
#include "../simidentity.h"

static TInt CheckIdentity() {
	_LIT8(KThree, "\x00\x00\x00\x03");
	_LIT8(KExplicitTwo, "\x00\x00\x00\x02");
	_LIT8(KLegacy, "\x00\x00\x00");
	_LIT8(KUnknown, "\x00\x00\x00\xff");
	_LIT8(KOdd, "\x07\x39\x01\x62\x17\x32\x54\x76\xff");
	_LIT8(KEven, "\x07\x31\x01\x62\x17\x32\x54\xf6\xff");
	_LIT8(KPlmn, "\x13\x70\x62");
	_LIT8(KTwo, "\x13\xf0\x62");
	TBuf8<3> home;
	if (DecodeSimIdentity(KOdd, KThree, home) || home != KPlmn)
		return 11;
	if (DecodeSimIdentity(KEven, KLegacy, home) || home != KPlmn)
		return 12;
	if (DecodeSimIdentity(KEven, KUnknown, home) || home != KPlmn)
		return 13;
	_LIT8(KShort, "\x04\x31\x01\x62\xf7\xff\xff\xff\xff");
	if (DecodeSimIdentity(KShort, KThree, home) != KErrCorrupt)
		return 14;
	if (DecodeSimIdentity(KShort, KLegacy, home) || home != KTwo)
		return 15;

	if (DecodeSimIdentity(KEven, KExplicitTwo, home) || home != KTwo)
		return 18;

	_LIT8(KOther, "\x07\x31\x21\x62\x17\x32\x54\xf6\xff");
	_LIT8(KOtherPlmn, "\x13\xf2\x62");
	if (DecodeSimIdentity(KOther, KNullDesC8, home) || home != KOtherPlmn)
		return 16;
	_LIT8(KReserved, "\x00\x00\x00\xf3");
	if (DecodeSimIdentity(KOther, KReserved, home) || home != KOtherPlmn)
		return 17;

	struct TMutation {
		TUint8 iIndex;
		TUint8 iValue;
	};
	static const TMutation KInvalid[] = {
		{0, 3}, {0, 9}, {1, 0x32}, {1, 0x39}, {1, 0xB1}, {5, 0x3E}, {6, 0xA4}, {7, 0x76}, {8, 0xF1}
	};
	for (TUint i = 0; i < sizeof(KInvalid) / sizeof(KInvalid[0]); ++i) {
		TBuf8<9> file(KEven);
		file[KInvalid[i].iIndex] = KInvalid[i].iValue;
		if (DecodeSimIdentity(file, KThree, home) != KErrCorrupt || home.Length())
			return 20 + i;
	}
	return KErrNone;
}

static TInt CheckHomeNetwork(RIscTest& aChannel) {
	_LIT8(KReadAd, "\x00\x00\x6c\x09\x14\x00\x00\x07\x0c\xba\x64\x00\xff\xff\x00\x00\x3f\x00\x7f\x20\x6f\xad\x00\x00\x00\x00");
	_LIT8(KThreeDigits, "\x00\x6c\x00\x09\x0e\x00\x07\x00\x0c\xbb\x64\x01\x00\x00\x00\x04\x00\x00\x00\x03");
	if (aChannel.Exchange(KReadAd, KThreeDigits) != KErrNone)
		return 1;

	_LIT8(KHome, "\x00\x00\x6c\x09\x06\x00\x00\x07\x00\x19\x2f\x00");
	_LIT8(KHomeReply, "\x00\x6c\x00\x09\x0a\x00\x07\x00\x00\x1a\x2f\x01\x13\x70\x62\x00");
	return aChannel.Exchange(KHome, KHomeReply);
}

GLDEF_C TInt E32Main() {
	RIscTest channel;
	TInt r = CheckIdentity();
	if (r == KErrNone)
		r = channel.Open(7);
	if (r == KErrNone)
		r = CheckHomeNetwork(channel);
	channel.Close();
	RDebug::Print(_L("ISI HPLMN regression result %d"), r);
	return r;
}
