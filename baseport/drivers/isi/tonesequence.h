#ifndef __TONE_SEQUENCE_H__
#define __TONE_SEQUENCE_H__

#include <drivers/tone_note.h>

// A Nokia tone sequence: a byte with its kind, the time unit, then notes, key tones or one tone, and the end code
class ToneSequence {
public:
	static TBool HasNotes(const TDesC8& aSequence);
	static TBool FindKey(TUint aKey, TInt& aFirstHz, TInt& aSecondHz);
	// Returns the number of notes or KErrArgument
	static TInt Decode(const TDesC8& aSequence, TToneNote* aNotes, TInt aCapacity);
};

#endif
