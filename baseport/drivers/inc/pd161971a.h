#ifndef __PD161971A_H__
#define __PD161971A_H__

#include <display_panel.h>

class TPd161971a : public MDisplayPanel {
public:
	virtual const TDisplayGeometry& Geometry() const;
	virtual const TDisplayBusTiming& BusTiming() const;
	virtual void Initialise(MDisplayBus& aBus);
	virtual void SwitchOn(MDisplayBus& aBus);
	virtual void SwitchOff(MDisplayBus& aBus);
	virtual void StartFrame(MDisplayBus& aBus, TInt aLeft, TInt aFirstRow, TInt aRight, TInt aEndRow);
};

#endif
