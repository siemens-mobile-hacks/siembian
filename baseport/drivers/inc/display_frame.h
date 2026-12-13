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

// The frame buffer of the board's display, implemented by its display extension: for kernel-side drivers, which
// cannot take the display HAL's answers into kernel memory
class DisplayFrame {
public:
	IMPORT_C static void GetInfo(TVideoInfoV01& aInfo);
	IMPORT_C static void Update(TInt aFirstRow, TInt aEndRow);
	IMPORT_C static void UpdateRect(const TDisplayDamage& aDamage);
};

#endif
