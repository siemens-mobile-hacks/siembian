#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include <drivers/display_frame.h>
#include "../accel/bitmap_rle.h"

class RDisplayTest : public RBusLogicalChannel {
public:
	using RBusLogicalChannel::DoControl;

	TInt Open(const TVersion& aVersion) {
		_LIT(KName, "DisplayDriver");
		return DoCreate(KName, aVersion, KNullUnit, NULL, NULL);
	}

	TInt Rows(TUint aFirst, TUint aCount) {
		TUint32 rect[] = { 0xFFFFFFFF, aFirst | (aCount << 16) };
		return DoControl(9, rect);
	}
};

static TInt CheckUpdates(RDisplayTest& aDisplay) {
	TInt r = aDisplay.Open(TVersion(1, 1, 1063));
	if (r != KErrNone)
		return r;

	TVideoInfoV01Buf info;
	r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalCurrentModeInfo, &info, NULL);
	if (r != KErrNone)
		return r;
	if (info().iBitsPerPixel != 16 || info().iSizeInPixels.iHeight != 320 || info().iOffsetBetweenLines != 480)
		return KErrNotSupported;
	TUint8* pixels = reinterpret_cast<TUint8*>(info().iVideoAddress + info().iOffsetToFirstPixel);
	TDisplayFill fill = {0, 320, 0xA53C};
	r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalFillRows, &fill, NULL);
	if (r != KErrNone)
		return r;
	fill.iFirst = 34;
	fill.iEnd = 319;
	fill.iPixel = 0x17E2;
	r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalFillRows, &fill, NULL);
	if (r != KErrNone)
		return r;
	fill.iEnd = 321;
	if (UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalFillRows, &fill, NULL) != KErrArgument)
		return 14;
	const TUint16* image = reinterpret_cast<const TUint16*>(pixels);
	for (TInt i = 0; i < 320 * 240; ++i) {
		TUint16 expected = i >= 34 * 240 && i < 319 * 240 ? 0x17E2 : 0xA53C;
		if (image[i] != expected)
			return 15;
	}

	Mem::FillZ(pixels, 320 * 480);
	if (aDisplay.DoControl(8) != KErrNone)
		return 8;
	User::After(200000);

	if (aDisplay.DoControl(9) != KErrArgument)
		return 9;
	Mem::Fill(pixels, 320 * 480, 0xFF);
	if (UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRect, NULL, NULL) != KErrArgument)
		return 23;
	TDisplayDamage invalid = {239, 0, 241, 1};
	if (UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRect, &invalid, NULL) != KErrArgument)
		return 24;
	TDisplayDamage narrow = {35, 40, 71, 200};
	for (TInt y = narrow.iTop; y < narrow.iBottom; ++y)
		Mem::FillZ(pixels + y * 480 + 2 * (40 + y % 60), 2);
	if (UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRect, &narrow, NULL) != KErrNone)
		return 25;
	TDisplayDamage adjacent = {71, 40, 109, 200};
	if (UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRect, &adjacent, NULL) != KErrNone)
		return 26;
	User::After(100000);

	for (TInt y = 40; y < 120; ++y)
		Mem::FillZ(pixels + y * 480 + 32 * 2, 80 * 2);
	TUint32 wide[] = {32 | (160 << 16), 40 | (80 << 16)};
	if (aDisplay.DoControl(9, wide) != KErrNone)
		return 27;
	User::After(100000);
	TUint32 edge[] = {239 | (10 << 16), 319 | (10 << 16)};
	if (aDisplay.DoControl(9, edge) != KErrNone)
		return 28;
	User::After(100000);
	RDebug::Printf("Display windows ready");
	User::After(2000000);
	Mem::FillZ(pixels, 320 * 480);
	if (aDisplay.DoControl(8) != KErrNone)
		return 29;
	User::After(100000);
	Mem::Fill(pixels, 320 * 480, 0xFF);
	if (aDisplay.Rows(0, 0) || aDisplay.Rows(320, 1) || aDisplay.Rows(319, 10))
		return 10;
	User::After(100000);
	if (aDisplay.Rows(34, 137) || aDisplay.Rows(208, 1) || aDisplay.Rows(190, 18))
		return 11;
	User::After(200000);
	r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRows,
		reinterpret_cast<TAny*>(211), reinterpret_cast<TAny*>(246));
	if (r != KErrNone)
		return r;
	User::After(100000);
	RDebug::Printf("Display bands ready");
	User::After(2000000);

	if (aDisplay.DoControl(0x2B) || aDisplay.DoControl(8) || aDisplay.DoControl(0x2D) != 1)
		return 12;
	if (aDisplay.DoControl(0x2C) != KErrNone)
		return 13;
	r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalSetState, NULL, NULL);
	if (r != KErrNone)
		return r;
	Mem::FillZ(pixels, 320 * 480);
	Mem::Fill(pixels + 100 * 480, 120 * 480, 0xFF);
	r = UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalSetState, reinterpret_cast<TAny*>(1), NULL);
	if (r != KErrNone)
		return r;
	User::After(300000);
	RDebug::Printf("Display wake ready");
	User::After(2000000);
	return KErrNone;
}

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
		TInt iUpdateRows;
		TInt iColour;
		TInt iRotation;
	};
	const TLayout layouts[] = { { 1063, 22, 4, 12, 25 }, { 1071, 23, 5, 13, 26 } };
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
		if (info[layout.iUpdateRows] != 1 || info[layout.iUpdateRows - 1] != (layout.iBuild == 1063))
			return 7;
		aDisplay.Close();
	}
	return CheckUpdates(aDisplay);
}

static TInt CheckBitmapRuns() {
	const TUint8 colors[] = {0xFE, 0x00, 0xF8, 0xE0, 0x07, 0x02, 0x1F, 0x00, 0xFF, 0x34, 0x12};
	const TUint16 expected[] = {0xF800, 0x07E0, 0x001F, 0x001F, 0x001F, 0x1234};
	TUint16 pixels[6];
	if (!DecodeBitmapRuns(colors, sizeof(colors), pixels, 6))
		return 16;
	for (TInt i = 0; i < 6; ++i) {
		if (pixels[i] != expected[i])
			return 17;
	}
	if (DecodeBitmapRuns(colors, sizeof(colors) - 1, pixels, 6))
		return 18;
	if (DecodeBitmapRuns(colors, sizeof(colors), pixels, 4))
		return 19;

	const TUint8 mask[] = {0x7F, 0, 0xFE, 0x80, 0xFF};
	TUint8 alpha[130];
	if (!DecodeBitmapRuns(mask, sizeof(mask), alpha, 130))
		return 20;
	for (TInt i = 0; i < 128; ++i) {
		if (alpha[i] != 0)
			return 21;
	}
	if (alpha[128] != 0x80 || alpha[129] != 0xFF)
		return 22;
	return KErrNone;
}

GLDEF_C TInt E32Main() {
	RDisplayTest display;
	TInt r = Check(display);
	display.Close();
	if (r == KErrNone)
		r = CheckBitmapRuns();
	RDebug::Print(_L("Display layout regression result %d"), r);
	return r;
}
