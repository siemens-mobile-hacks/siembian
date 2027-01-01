#include <mt9m111.h>

const TUint8 KMt9m111Address = 0x5d;
const TUint KMt9m111Identity = 0x143a;
const TInt KNoPage = -1;

const TUint8 KPageMap = 0xf0;
const TUint8 KChipVersionCopy = 0xff;
const TUint16 KOperModeCtrl = 0x106;
const TUint16 KTpgCtrl = 0x148;

const TUint16 KOperModeDefectCorrEnable = 1 << 13;
const TUint16 KTpgColorBars = 7;
const TUint16 KTpgUnityWhiteBalance = 1 << 7;

// Automatic exposure, white balance and lens correction would change the colours of the bars.
static const TMt9m111Setting KColorBars[] = {
	{ KOperModeCtrl, KOperModeDefectCorrEnable }, { KTpgCtrl, KTpgColorBars | KTpgUnityWhiteBalance }
};

static TInt WriteRegister(MCameraBus& aBus, TUint8 aRegister, TUint16 aValue) {
	TBuf8<3> data;
	data.Append(aRegister);
	data.Append(aValue >> 8);
	data.Append(aValue & 0xff);
	return aBus.Transfer(KMt9m111Address, data, NULL);
}

TMt9m111::TMt9m111(const TMt9m111Module& aModule) : iModule(aModule), iIndex(0), iPage(KNoPage) {
}

const TCameraFrameSize& TMt9m111::FrameSize() const {
	return iModule.iFrameSize;
}

TInt TMt9m111::SelectPage(MCameraBus& aBus, TUint8 aPage) {
	if (aPage == iPage)
		return KErrNone;
	TInt r = WriteRegister(aBus, KPageMap, aPage);
	iPage = r == KErrNone ? aPage : KNoPage;
	return r;
}

TInt TMt9m111::Write(MCameraBus& aBus, const TMt9m111Setting& aSetting) {
	TInt r = SelectPage(aBus, aSetting.iRegister >> 8);
	return r == KErrNone ? WriteRegister(aBus, aSetting.iRegister & 0xff, aSetting.iValue) : r;
}

TInt TMt9m111::StartSetup(MCameraBus& aBus) {
	iIndex = 0;
	iPage = KNoPage;
	TInt r = SelectPage(aBus, 0);
	if (r != KErrNone)
		return r;
	TBuf8<1> reg;
	TBuf8<2> value;
	reg.Append(KChipVersionCopy);
	value.SetLength(2);
	r = aBus.Transfer(KMt9m111Address, reg, &value);
	if (r != KErrNone)
		return r;
	return ((value[0] << 8) | value[1]) == KMt9m111Identity ? KErrNone : KErrNotSupported;
}

TInt TMt9m111::ContinueSetup(MCameraBus& aBus, TInt& aDelayMs) {
	aDelayMs = 0;
	while (iIndex < iModule.iCount) {
		const TMt9m111Setting& setting = iModule.iSettings[iIndex++];
		if (setting.iRegister == KMt9m111Delay) {
			aDelayMs = setting.iValue;
			return KErrNone;
		}
		TInt r = Write(aBus, setting);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

TInt TMt9m111::ShowColorBars(MCameraBus& aBus) {
	for (TUint i = 0; i < sizeof(KColorBars) / sizeof(KColorBars[0]); ++i) {
		TInt r = Write(aBus, KColorBars[i]);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}
