#ifndef __DISPLAY_PANEL_H__
#define __DISPLAY_PANEL_H__

#include <e32def.h>

// A parallel display bus: command and data bytes, and the control lines a panel may drive by hand
class MDisplayBus {
public:
	virtual void WriteCommand(TUint8 aValue) = 0;
	virtual void WriteData(TUint8 aValue) = 0;
	virtual void HoldControlLines(TBool aCommandHigh, TBool aReadHigh) = 0;
	virtual void ReleaseControlLines() = 0;
	virtual void SetReset(TBool aAsserted) = 0;
};

// Bus cycle timing in bus clock periods
struct TDisplayBusTiming {
	TUint8 iAddressDelay;
	TUint8 iAccessCycle;
	TUint8 iDataDelay;
	TUint8 iChipSelectActive;
	TUint8 iChipSelectInactive;
	TUint8 iStrobeActive;
	TUint8 iStrobeInactive;
};

struct TDisplayGeometry {
	TInt iWidth;
	TInt iHeight;
	TInt iWidthInTwips;
	TInt iHeightInTwips;
	// Rows of the vertical blanking, which starts with the frame sync pulse. 0: the panel gives no pulse
	TInt iBlankRows;
};

// A panel takes frames of 16-bit pixels sent high byte first
class MDisplayPanel {
public:
	virtual const TDisplayGeometry& Geometry() const = 0;
	virtual const TDisplayBusTiming& BusTiming() const = 0;
	virtual void Initialise(MDisplayBus& aBus) = 0;
	virtual void SwitchOn(MDisplayBus& aBus) = 0;
	virtual void SwitchOff(MDisplayBus& aBus) = 0;
	virtual void StartFrame(MDisplayBus& aBus, TInt aLeft, TInt aFirstRow, TInt aRight, TInt aEndRow) = 0;
};

#endif
