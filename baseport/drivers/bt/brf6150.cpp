#include "brf6150.h"
#include "wire.h"

static const TUint8 KPatch[] = {
#include <brf6150.inc>
};

_LIT8(KReset, "\x01\x03\x0c\x00");
_LIT8(KReadVersion, "\x01\x01\x10\x00");
_LIT8(KTiVersion, "\x02\x00\x00\x02\x0d\x00\x1b\x0e");
_LIT8(KReadPatch, "\x01\x22\xff\x00");
_LIT8(KPatchVersion, "\xff\x00\x04\x1b\x22\x04");

const TUint KSetBaudRate = 0xff36;

TPtrC8 TBrf6150::Start() {
	iRate = EBps115200;
	iOffset = 0;
	iStage = EReset;
	return KReset();
}

TPtrC8 TBrf6150::NextCommandL(TUint aOpcode, const TDesC8& aData) {
	switch (iStage) {
		case EReset:
			iStage = EVersion;
			return KReadVersion();
		case EVersion:
			if (aData != KTiVersion)
				User::Leave(KErrNotSupported);
			iStage = EPatch;
			break;
		case EPatch:
			if (aOpcode == KSetBaudRate)
				iRate = EBps921600;
			break;
		case EVerify:
			if (aData != KPatchVersion)
				User::Leave(KErrCorrupt);
			return KNullDesC8();
	}

	if (iOffset == sizeof(KPatch)) {
		iStage = EVerify;
		return KReadPatch();
	}
	const TCommandHeader& next = *reinterpret_cast<const TCommandHeader*>(KPatch + iOffset);
	TInt length = sizeof(next) + next.iLength;
	TPtrC8 command(KPatch + iOffset, length);
	iOffset += length;
	return command;
}
