#include "midi_file.h"

static TUint32 ReadBigEndian(const TUint8* aData, TInt aBytes) {
	TUint32 value = 0;
	for (TInt i = 0; i < aBytes; ++i)
		value = (value << 8) | aData[i];
	return value;
}

struct TMidiTrack {
	TInt Variable();
	TInt Advance();
	TInt Read(TUint32& aTempo, TMidiEvent& aEvent);
	const TUint8* iPos;
	const TUint8* iEnd;
	TUint32 iTick;
	TUint8 iStatus;
};

TInt TMidiTrack::Variable() {
	TInt value = 0;
	for (TInt i = 0; i < 4 && iPos < iEnd; ++i) {
		TUint8 b = *iPos++;
		value = (value << 7) | (b & 127);
		if (!(b & 128))
			return value;
	}
	return KErrCorrupt;
}

TInt TMidiTrack::Advance() {
	TInt delta = Variable();
	if (delta < 0 || iTick + delta < iTick)
		return KErrCorrupt;
	iTick += delta;
	return KErrNone;
}

TInt TMidiTrack::Read(TUint32& aTempo, TMidiEvent& aEvent) {
	if (iPos == iEnd)
		return KErrCorrupt;
	if (*iPos & 128)
		iStatus = *iPos++;
	if (iStatus == 0xff || iStatus == 0xf0 || iStatus == 0xf7) {
		if (iPos == iEnd)
			return KErrCorrupt;
		TInt type = iStatus == 0xff ? *iPos++ : -1;
		iStatus = 0;
		TInt size = Variable();
		if (type >= 128 || size < 0 || size > iEnd - iPos)
			return KErrCorrupt;
		if (type == 0x2f)
			return !size && iPos == iEnd ? KErrEof : KErrCorrupt;
		if (type == 0x51) {
			if (size != 3)
				return KErrCorrupt;
			aTempo = ReadBigEndian(iPos, 3);
			if (!aTempo)
				return KErrCorrupt;
			aEvent.iStatus = KMidiTempoEvent;
			aEvent.iFirst = iPos[0];
			aEvent.iSecond = iPos[1];
			aEvent.iReserved = iPos[2];
		}
		iPos += size;
	} else {
		if (!iStatus || iStatus >= 0xf0)
			return KErrCorrupt;
		TInt count = (iStatus & 0xe0) == 0xc0 ? 1 : 2;
		if (iEnd - iPos < count)
			return KErrCorrupt;
		aEvent.iStatus = iStatus;
		aEvent.iFirst = *iPos++;
		if (count == 2)
			aEvent.iSecond = *iPos++;
		if (aEvent.iFirst >= 128 || aEvent.iSecond >= 128)
			return KErrCorrupt;
	}
	return Advance();
}

static TInt DecodeMidiFile(const TDesC8& aFile, RArray<TMidiEvent>& aEvents, TBool& aFixedTime) {
	const TUint8* pos = aFile.Ptr();
	const TUint8* end = pos + aFile.Length();
	if (aFile.Length() < 14 || ReadBigEndian(pos, 4) != 0x4d546864)
		return KErrCorrupt;
	TUint32 size = ReadBigEndian(pos + 4, 4);
	if (size < 6 || size > TUint32(aFile.Length() - 8))
		return KErrCorrupt;
	TInt format = ReadBigEndian(pos + 8, 2);
	TInt count = ReadBigEndian(pos + 10, 2);
	TInt division = ReadBigEndian(pos + 12, 2);
	if (!division || !count || (!format && count != 1))
		return KErrCorrupt;
	if (format > 2 || count > 32)
		return KErrNotSupported;
	TUint32 units = division * 5000;
	TUint32 fixed = 0;
	if (division & 0x8000) {
		TInt rate = 256 - (division >> 8);
		TInt ticks = division & 255;
		if (!ticks || (rate != 24 && rate != 25 && rate != 29 && rate != 30))
			return KErrCorrupt;
		fixed = rate == 29 ? 1001 : 200;
		units = (rate == 29 ? 150 : rate) * ticks;
	}
	aFixedTime = fixed != 0;
	pos += 8 + size;
	TMidiTrack tracks[32] = {};
	TInt found = 0;
	while (pos < end) {
		if (end - pos < 8)
			return KErrCorrupt;
		TUint32 type = ReadBigEndian(pos, 4);
		size = ReadBigEndian(pos + 4, 4);
		pos += 8;
		if (type == 0x4d546864 || size > TUint32(end - pos))
			return KErrCorrupt;
		if (type == 0x4d54726b) {
			if (found == count)
				return KErrCorrupt;
			TMidiTrack& track = tracks[found++];
			track.iPos = pos;
			track.iEnd = pos + size;
			if (track.Advance() != KErrNone)
				return KErrCorrupt;
		}
		pos += size;
	}
	if (found != count)
		return KErrCorrupt;
	TUint32 tempo = KMidiDefaultUs;
	TUint32 tick = 0;
	TUint64 time = 0;
	TInt pattern = 0;
	for (;;) {
		TMidiTrack* next = NULL;
		for (TInt i = pattern; i < count; ++i) {
			if (tracks[i].iPos && (!next || tracks[i].iTick < next->iTick))
				next = &tracks[i];
			if (format == 2)
				break;
		}
		if (!next)
			break;
		time += TUint64(next->iTick - tick) * (fixed ? fixed : tempo);
		tick = next->iTick;
		TUint64 slot = time / units;
		if (slot > KMaxTUint32)
			return KErrOverflow;
		TMidiEvent event = { TUint32(slot), 0, 0, 0, 0 };
		TInt r = next->Read(tempo, event);
		if (r == KErrEof) {
			next->iPos = NULL;
			if (format != 2)
				continue;
			++pattern;
			if (pattern == count)
				continue;
			tick = 0;
			tempo = KMidiDefaultUs;
			event.iStatus = 0xff;
			r = KErrNone;
		}
		if (r != KErrNone)
			return r;
		if (event.iStatus && !(fixed && event.iStatus == KMidiTempoEvent)) {
			r = aEvents.Append(event);
			if (r != KErrNone)
				return r;
		}
	}
	TMidiEvent finish = { TUint32(time / units), 0xff, 0x2f, 0, 0 };
	return aEvents.Append(finish);
}

TInt ParseMidiFile(const TDesC8& aFile, RArray<TMidiEvent>& aEvents, TBool* aFixedTime) {
	aEvents.Reset();
	TBool fixed = EFalse;
	TInt r = DecodeMidiFile(aFile, aEvents, fixed);
	if (r != KErrNone) {
		aEvents.Reset();
		return r;
	}
	if (aFixedTime)
		*aFixedTime = fixed;
	return KErrNone;
}
