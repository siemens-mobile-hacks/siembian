#ifndef __JBT6K71_H__
#define __JBT6K71_H__

#include <display_panel.h>

class TJbt6k71 : public MDisplayPanel {
public:
	virtual const TDisplayGeometry& Geometry() const;
	virtual const TDisplayBusTiming& BusTiming() const;
	virtual void Initialise(MDisplayBus& aBus);
	virtual void SwitchOn(MDisplayBus& aBus);
	virtual void SwitchOff(MDisplayBus& aBus);
	virtual void StartFrame(MDisplayBus& aBus, TInt aLeft, TInt aFirstRow, TInt aRight, TInt aEndRow);
};

#endif
