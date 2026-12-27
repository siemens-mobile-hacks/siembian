#ifndef __DISPLAY_FRAME_H__
#define __DISPLAY_FRAME_H__

#include <videodriver.h>

enum TDisplayAcceleratorHal {
	EDisplayHalFillRows = 0x100,
	EDisplayHalDirtyRows,
	EDisplayHalDirtyRect
};

struct TDisplayDamage {
	TInt iLeft;
	TInt iTop;
	TInt iRight;
	TInt iBottom;
};

struct TDisplayFill {
	TInt iFirst;
	TInt iEnd;
	TUint16 iPixel;
};

// The board's display for kernel-side drivers, which cannot take the display HAL's answers into kernel memory. Its
// extension owns the frame buffer and the backlight: the light is on only while the panel shows a picture
class DisplayFrame {
public:
	IMPORT_C static void GetInfo(TVideoInfoV01& aInfo);
	IMPORT_C static void Update(TInt aFirstRow, TInt aEndRow);
	IMPORT_C static void UpdateRect(const TDisplayDamage& aDamage);
	// 0 switches the backlight off and keeps the brightness
	IMPORT_C static void SetBacklight(TInt aPercent);
};

#endif
