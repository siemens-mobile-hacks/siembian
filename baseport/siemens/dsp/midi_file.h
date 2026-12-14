#ifndef __SIEMENS_MIDI_FILE_H__
#define __SIEMENS_MIDI_FILE_H__

#include "midi_channel.h"

TInt ParseMidiFile(const TDesC8& aFile, RArray<TMidiEvent>& aEvents, TBool* aFixedTime = NULL);

#endif
