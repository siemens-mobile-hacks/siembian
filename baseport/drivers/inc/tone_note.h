#ifndef __TONE_NOTE_H__
#define __TONE_NOTE_H__

#include <e32cmn.h>

const TInt KToneEndless = -1;
const TUint16 KToneLoopEndless = 0xFFFF;
const TInt KToneMaxNotes = 1024;
const TInt KToneMaxMs = 255 * 255;
const TInt KToneMaxVolume = 10;

// A note without frequencies is a pause. After the note the player goes iLoopNotes notes back, iLoopCount times. The
// loops do not overlap.
struct TToneNote {
	TUint16 iFirstHz;
	TUint16 iSecondHz;
	TInt32 iDurationMs;
	TUint16 iLoopNotes;
	TUint16 iLoopCount;
};

__ASSERT_COMPILE(sizeof(TToneNote) == 12);

#endif
