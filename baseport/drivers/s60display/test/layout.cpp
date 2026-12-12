#include <e32debug.h>
#include <e32std.h>

class RDisplayTest : public RBusLogicalChannel {
public:
	using RBusLogicalChannel::DoControl;

	TInt Open(const TVersion& aVersion) {
		_LIT(KName, "DisplayDriver");
		return DoCreate(KName, aVersion, KNullUnit, NULL, NULL);
	}
};

static TInt Check(RDisplayTest& aDisplay) {
	_LIT(KFile, "d_display.ldd");
	TInt r = User::LoadLogicalDevice(KFile);
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	if (aDisplay.Open(TVersion(1, 2, 1063)) != KErrNotSupported)
		return 1;
	if (aDisplay.Open(TVersion(1, 1, 1064)) != KErrNotSupported)
		return 2;

	struct TLayout {
		TInt iBuild;
		TInt iWords;
		TInt iColour;
		TInt iRotation;
	};
	const TLayout layouts[] = { { 1063, 22, 12, 25 }, { 1071, 23, 13, 26 } };
	for (TInt i = 0; i < 2; ++i) {
		const TLayout& layout = layouts[i];
		r = aDisplay.Open(TVersion(1, 1, layout.iBuild));
		if (r != KErrNone)
			return r;
		TUint32 info[24];
		Mem::Fill(info, sizeof(info), 0xFF);
		r = aDisplay.DoControl(11, info);
		if (r != KErrNone)
			return r;
		if (info[layout.iWords] != 0xFFFFFFFF || info[layout.iWords - 1] == 0xFFFFFFFF)
			return 3;
		if (info[layout.iColour] != 1 || info[layouts[1 - i].iColour] != 0)
			return 4;
		TInt rotation = -1;
		if (aDisplay.DoControl(layout.iRotation, &rotation) != KErrNone || rotation != 0)
			return 5;
		if (aDisplay.DoControl(layouts[1 - i].iRotation, &rotation) != KErrNotSupported)
			return 6;
		aDisplay.Close();
	}
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RDisplayTest display;
	TInt r = Check(display);
	display.Close();
	RDebug::Print(_L("Display layout regression result %d"), r);
	return r;
}
