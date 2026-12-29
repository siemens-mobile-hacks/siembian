#ifndef __MMFEVENT_H__
#define __MMFEVENT_H__

#include <e32std.h>

// The name and the layout follow mmfcontrollerframeworkbase.h.
struct TMMFEvent {
	TUid iEventType;
	TInt iErrorCode;
	TInt iReserved;
};

const TInt KMMFEventCategoryPlaybackComplete = 0x101f7ea0;

#endif
