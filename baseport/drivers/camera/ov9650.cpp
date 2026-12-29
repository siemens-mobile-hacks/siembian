#include <ov9650.h>

const TUint8 KOv9650Address = 0x30;
const TUint KOv9650Identity = 0x9652;

static const TOv9650Setting KColorBars[] = {
	{ 0x13, 0xe0 }, { 0x00, 0 }, { 0x10, 0 }, { 0xa1, 0 }, { 0x04, 0 }, { 0x8d, 0x12 }
};

static TInt WriteSetting(MCameraBus& aBus, const TOv9650Setting& aSetting) {
	TBuf8<2> data;
	data.Append(aSetting.iRegister);
	data.Append(aSetting.iValue);
	return aBus.Transfer(KOv9650Address, data, NULL);
}

TOv9650::TOv9650(const TOv9650Module& aModule) : iModule(aModule), iIndex(0) {
}

const TCameraFrameSize& TOv9650::FrameSize() const {
	return iModule.iFrameSize;
}

TInt TOv9650::StartSetup(MCameraBus& aBus) {
	iIndex = 0;
	TBuf8<1> reg;
	TBuf8<1> value;
	TUint id = 0;
	for (TUint address = 0x0a; address <= 0x0b; ++address) {
		reg.Fill(address, 1);
		value.SetLength(1);
		TInt r = aBus.Transfer(KOv9650Address, reg, &value);
		if (r != KErrNone)
			return r;
		id = (id << 8) | value[0];
	}
	return id == KOv9650Identity ? KErrNone : KErrNotSupported;
}

TInt TOv9650::ContinueSetup(MCameraBus& aBus, TInt& aDelayMs) {
	aDelayMs = 0;
	while (iIndex < iModule.iCount) {
		const TOv9650Setting& setting = iModule.iSettings[iIndex++];
		if (setting.iRegister == KOv9650Delay) {
			aDelayMs = setting.iValue;
			return KErrNone;
		}
		TInt r = WriteSetting(aBus, setting);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}

TInt TOv9650::ShowColorBars(MCameraBus& aBus) {
	for (TUint i = 0; i < sizeof(KColorBars) / sizeof(KColorBars[0]); ++i) {
		TInt r = WriteSetting(aBus, KColorBars[i]);
		if (r != KErrNone)
			return r;
	}
	return KErrNone;
}
