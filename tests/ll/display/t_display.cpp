#include <e32std.h>
#include <drivers/display_frame.h>
#include <e32svr.h>
#include <hal.h>
#include <u32hal.h>
#include "hostlink.h"
#include "tap.h"

// The DMA moves bursts of 16 pixels, so an update may be wider than its rectangle.
const TInt KUpdateMargin = 16;
const TInt KUpdateUs = 100000;
const TUint16 KRed = 0xF800;
const TUint16 KGreen = 0x07E0;
const TUint16 KBlue = 0x001F;

struct TFrame {
	TInt Open();
	TUint16* Row(TInt aY) const;

	TSize iSize;
	TInt iAddress;
	TInt iStride;
};

TInt TFrame::Open() {
	TInt r = HAL::Get(HAL::EDisplayXPixels, iSize.iWidth);
	if (r == KErrNone)
		r = HAL::Get(HAL::EDisplayYPixels, iSize.iHeight);
	if (r == KErrNone)
		r = HAL::Get(HAL::EDisplayMemoryAddress, iAddress);
	TInt modeOrStride = 0;
	if (r == KErrNone)
		r = HAL::Get(HAL::EDisplayMode, modeOrStride);
	if (r == KErrNone)
		r = HAL::Get(HAL::EDisplayOffsetBetweenLines, modeOrStride);
	iStride = modeOrStride;
	return r;
}

TUint16* TFrame::Row(TInt aY) const {
	return reinterpret_cast<TUint16*>(iAddress + aY * iStride);
}

static TInt FillRows(TInt aFirst, TInt aEnd, TUint16 aPixel) {
	TDisplayFill fill = { aFirst, aEnd, aPixel };
	return UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalFillRows, &fill, NULL);
}

static TInt ShowRows(TInt aFirst, TInt aEnd) {
	return UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRows, reinterpret_cast<TAny*>(aFirst),
		reinterpret_cast<TAny*>(aEnd));
}

static TInt ShowRect(const TRect& aRect) {
	TDisplayDamage damage = { aRect.iTl.iX, aRect.iTl.iY, aRect.iBr.iX, aRect.iBr.iY };
	return UserSvr::HalFunction(EHalGroupDisplay, EDisplayHalDirtyRect, &damage, NULL);
}

static TBool IsShown(TUint16 aPixel, const TRect& aRect) {
	TInt red = (aPixel >> 11) * 255 / 31;
	TInt green = ((aPixel >> 5) & 63) * 255 / 63;
	TInt blue = (aPixel & 31) * 255 / 31;
	TBuf8<64> command;
	command.Format(_L8("SCREEN_COLOR %02X%02X%02X %d %d %d %d"), red, green, blue,
		aRect.iTl.iX, aRect.iTl.iY, aRect.iBr.iX, aRect.iBr.iY);
	return HostLink::Run(reinterpret_cast<const char*>(command.PtrZ())) == KErrNone;
}

static void TestArguments(const TSize& aSize) {
	Tap::Equal(FillRows(0, aSize.iHeight + 1, KRed), KErrArgument, "a fill below the screen is refused");
	Tap::Equal(FillRows(5, 5, KRed), KErrArgument, "an empty fill is refused");
	Tap::Equal(ShowRows(-1, 5), KErrArgument, "an update above the screen is refused");
	Tap::Equal(ShowRect(TRect(0, 0, aSize.iWidth + 1, 1)), KErrArgument, "an update beside the screen is refused");
	Tap::Equal(ShowRect(TRect(10, 10, 10, 20)), KErrArgument, "an empty update is refused");
}

static TBool HasPixels(const TFrame& aFrame, TInt aFirst, TInt aEnd, TUint16 aPixel) {
	for (TInt y = aFirst; y < aEnd; ++y) {
		const TUint16* row = aFrame.Row(y);
		for (TInt x = 0; x < aFrame.iSize.iWidth; ++x) {
			if (row[x] != aPixel)
				return EFalse;
		}
	}
	return ETrue;
}

static void DrawRect(const TFrame& aFrame, const TRect& aRect, TUint16 aPixel) {
	for (TInt y = aRect.iTl.iY; y < aRect.iBr.iY; ++y) {
		TUint16* row = aFrame.Row(y);
		for (TInt x = aRect.iTl.iX; x < aRect.iBr.iX; ++x)
			row[x] = aPixel;
	}
}

static void TestFill(const TFrame& aFrame) {
	TInt top = aFrame.iSize.iHeight / 4 + 1;
	TInt bottom = aFrame.iSize.iHeight / 2 + 1;
	Tap::Equal(FillRows(0, aFrame.iSize.iHeight, KBlue), KErrNone, "fill the frame");
	Tap::Equal(FillRows(top, bottom, KRed), KErrNone, "fill some rows");
	Tap::Check(HasPixels(aFrame, top, bottom, KRed), "the rows are filled");
	Tap::Check(HasPixels(aFrame, 0, top, KBlue), "the rows above keep their pixels");
	Tap::Check(HasPixels(aFrame, bottom, aFrame.iSize.iHeight, KBlue), "the rows below keep their pixels");
}

// The rest of the frame has another colour than the updated part, so that pixels from a wrong place are visible.
static void TestUpdates(const TFrame& aFrame) {
	TInt width = aFrame.iSize.iWidth;
	TInt height = aFrame.iSize.iHeight;
	FillRows(0, height, KBlue);
	Tap::Equal(ShowRows(0, height), KErrNone, "update the screen");
	Tap::Check(IsShown(KBlue, TRect(0, 0, width, height)), "the whole screen changes");

	TInt top = height / 4 + 1;
	TInt bottom = height / 2 + 1;
	FillRows(0, height, KGreen);
	FillRows(top, bottom, KRed);
	Tap::Equal(ShowRows(top, bottom), KErrNone, "update some rows");
	Tap::Check(IsShown(KRed, TRect(0, top, width, bottom)), "the rows change");
	Tap::Check(IsShown(KBlue, TRect(0, 0, width, top)), "the rows above stay");
	Tap::Check(IsShown(KBlue, TRect(0, bottom, width, height)), "the rows below stay");

	TRect rect(width / 3 + 1, bottom + 7, width / 2 + 2, bottom + 30);
	FillRows(0, height, KRed);
	DrawRect(aFrame, rect, KGreen);
	Tap::Equal(ShowRect(rect), KErrNone, "update a rectangle");
	Tap::Check(IsShown(KGreen, rect), "the rectangle changes");
	Tap::Check(IsShown(KBlue, TRect(0, rect.iTl.iY, rect.iTl.iX - KUpdateMargin, rect.iBr.iY)), "the left side stays");
	Tap::Check(IsShown(KBlue, TRect(rect.iBr.iX + KUpdateMargin, rect.iTl.iY, width, rect.iBr.iY)),
		"the right side stays");
	Tap::Check(IsShown(KBlue, TRect(0, bottom, width, rect.iTl.iY)), "the rows between stay");
}

static void TestPower(const TFrame& aFrame) {
	TRect screen(aFrame.iSize);
	Tap::Equal(HAL::Set(HAL::EDisplayState, EFalse), KErrNone, "switch the display off");
	Tap::Equal(ShowRows(0, aFrame.iSize.iHeight), KErrNone, "update a display that is off");
	User::After(KUpdateUs);
	FillRows(0, aFrame.iSize.iHeight, KGreen);
	Tap::Equal(HAL::Set(HAL::EDisplayState, ETrue), KErrNone, "switch the display on");
	Tap::Check(IsShown(KGreen, screen), "the display starts with the current frame");
	FillRows(0, aFrame.iSize.iHeight, KBlue);
	ShowRows(0, aFrame.iSize.iHeight);
	Tap::Check(IsShown(KBlue, screen), "updates work after the display was off");
}

GLDEF_C TInt E32Main() {
	TFrame frame;
	TInt r = frame.Open();
	Tap::Equal(r, KErrNone, "find the frame");
	if (r != KErrNone)
		return Tap::Finish();
	TestArguments(frame.iSize);
	TestFill(frame);
	if (HostLink::IsEmulator()) {
		TestUpdates(frame);
		TestPower(frame);
	} else {
		Tap::Skip("updates", "only the emulator can read the screen");
	}
	return Tap::Finish();
}
