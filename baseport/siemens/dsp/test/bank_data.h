#ifndef __MIDI_TEST_BANK_DATA_H__
#define __MIDI_TEST_BANK_DATA_H__

#include <kernel/kern_priv.h>
#include <pmb8876_dsp.h>

static const TUint16 KBank[] = {
#include <el71-midi.inc>
};
static TUint16 TheWords[256];

static TInt CheckBank() {
	TUint16 starts[34];
	TInt r = Pmb8876Dsp::ReadData(0x5ef5, starts, 34);
	if (r != KErrNone)
		return r;
	TInt pos = 0;
	TUint16 address = 0x1398;
	for (TInt i = 0; i < 34; ++i) {
		if (starts[i] != address) {
			Kern::Printf("MIDI instrument %d at %04x expected %04x", i, starts[i], address);
			return 1;
		}
		TInt left = KBank[pos] - 1;
		pos += 2;
		while (left > 0) {
			TInt count = Min(left, 256);
			r = Pmb8876Dsp::ReadData(address, TheWords, count);
			if (r != KErrNone)
				return r;
			for (TInt j = 0; j < count; ++j) {
				if (TheWords[j] != KBank[pos + j]) {
					Kern::Printf("MIDI mismatch at %04x got %04x expected %04x", address + j, TheWords[j], KBank[pos + j]);
					return 2;
				}
			}
			address += count;
			pos += count;
			left -= count;
		}
	}
	return pos == 5469 ? KErrNone : 3;
}

#endif
