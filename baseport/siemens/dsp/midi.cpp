#include "midi.h"

static const TUint16 KInstruments[] = {
#include <el71-instruments.inc>
};
static const TUint16 KPitch[] = {
#include <el71-pitch.inc>
};
static const TUint16 KBend[] = {
#include <el71-bend.inc>
};
static const TUint8 KDrumPan[] = {
#include <el71-drums.inc>
};
static const TUint8 KVelocity[] = {
#include <el71-velocity.inc>
};

enum TMidiControl {
	EVolume = 7,
	EPan = 10,
	ESustain = 64,
	EAllSoundOff = 120,
	EAllNotesOff = 123,
	EPitchBend = 0xe0
};

const TInt KDrums = 9;
const TInt KAllChannels = -1;
const TUint16 KEnd = 0x8000;
const TUint16 KEmpty = 0xb800;

void TMidiSynth::Reset(TInt aRateHz) {
	memclr(iVoices, sizeof(iVoices));
	iRateHz = aRateHz;
	iMasterVolume = 15;
	iVolumeVoice = KVoices;
	iBalance = 0;
	iPitchCents = 0;
	ResetPass();
}

void TMidiSynth::ResetPass() {
	memclr(iChannels, sizeof(iChannels));
	for (TInt i = 0; i < 16; ++i) {
		iChannels[i].iVolume = 100;
		iChannels[i].iPan = 64;
	}
	iPanVoice = KVoices;
	iPitchVoice = KVoices;
	iNext = 0;
	iUpdate = 0;
}

TBool TMidiSynth::EndPass() {
	for (TInt i = 0; i < KVoices; ++i) {
		if (!iVoices[i].iVelocity)
			continue;
		TUint16* words = Append(2, 1);
		if (!words)
			return EFalse;
		words[0] = 0x2000 | i;
		words[1] = KEnd | i;
		iVoices[i].iVelocity = 0;
	}
	ResetPass();
	return ETrue;
}

void TMidiSynth::StartSlot(TUint16* aWords, TInt aVolume, TInt aBalance, TInt aPitchCents) {
	iWords = aWords;
	iWords[0] = KEmpty;
	iLength = 0;
	iLast = 0;
	if (aBalance != iBalance) {
		iBalance = aBalance;
		iPanVoice = 0;
	}
	if (aPitchCents != iPitchCents) {
		iPitchCents = aPitchCents;
		iPitchVoice = 0;
	}
	if (aVolume != iMasterVolume) {
		iMasterVolume = aVolume;
		iVolumeVoice = 0;
	}
	if (iPanVoice < KVoices)
		Update(KAllChannels, EPan, iPanVoice);
	if (iPitchVoice < KVoices)
		Update(KAllChannels, EPitchBend, iPitchVoice);
	if (iVolumeVoice < KVoices)
		Update(KAllChannels, EVolume, iVolumeVoice);
}

TUint16* TMidiSynth::Append(TInt aCount, TInt aLast) {
	if (iLength + aCount > 64)
		return NULL;
	iWords[iLast] &= ~KEnd;
	TUint16* dest = iWords + iLength;
	iLast = iLength + aLast;
	iLength += aCount;
	return dest;
}

TInt TMidiSynth::BalancedPan(TInt aPan) const {
	if (!iBalance)
		return aPan;
	if (iBalance > 0)
		return (aPan * (100 - iBalance) + 50) / 100;
	return aPan + ((127 - aPan) * -iBalance + 50) / 100;
}

void TMidiSynth::Pan(TUint16* aWords, TInt aIndex) {
	const TVoice& voice = iVoices[aIndex];
	aWords[0] = KEnd | 0x2800 | aIndex;
	aWords[1] = ((voice.iInstrument[1] & 0xe000) >> 5) | BalancedPan(iChannels[voice.iChannel].iPan);
}

void TMidiSynth::Volume(TUint16* aWords, TInt aIndex) {
	const TVoice& voice = iVoices[aIndex];
	aWords[0] = KEnd | 0x1000 | aIndex;
	aWords[1] = (voice.iInstrument[1] & 0xe000) | Level(voice.iVelocity, iChannels[voice.iChannel].iVolume) | 1;
}

TUint16 TMidiSynth::Level(TInt aVelocity, TInt aVolume) const {
	aVolume = (aVolume * iMasterVolume + 7) / 15;
	TInt index = (aVelocity * aVolume + 126) / 127;
	return (index == 127 ? 31 : KVelocity[index]) << 8;
}

TUint16 TMidiSynth::Frequency(TInt aKey, TInt aBend, TInt aCents) const {
	if (aCents)
		aKey = Min(127, Max(0, aKey + aCents / 100));
	TInt pitch = KPitch[aKey % 12];
	TInt octave = Max(0, aKey / 12 - 1);
	if (aBend || aCents % 100) {
		TInt bend = ((Abs(aBend) * 1000 + 4096) >> 13) * 2;
		TInt offset = (aCents % 100) * 10 + (aBend < 0 ? -bend : bend);
		TInt factor = KBend[(Abs(offset) + 6) / 12];
		TInt scaled = offset < 0 ? pitch * 1000000 / factor : pitch * factor;
		if (scaled < KPitch[0] * 1000) {
			scaled *= 2;
			octave = Max(0, octave - 1);
		} else if (scaled > KPitch[12] * 1000) {
			scaled = (scaled + 1) / 2;
			octave = Min(7, octave + 1);
		}
		pitch = (scaled + 500) / 1000;
	}
	if (iRateHz != 32000)
		pitch = (pitch * 32000 + iRateHz / 2) / iRateHz;
	return (pitch << 6) | (octave << 2);
}

void TMidiSynth::Pitch(TUint16* aWords, TInt aIndex) {
	const TVoice& voice = iVoices[aIndex];
	const TUint16* inst = voice.iInstrument;
	TInt type = inst[1] >> 13;
	aWords[0] = KEnd | 0x1800 | aIndex;
	aWords[1] = Frequency(voice.iKey, iChannels[voice.iChannel].iBend, iPitchCents);
	aWords[2] = (inst[2] >> 12) | (type < 2 ? (inst[2] & 0xf0) : 0x10);
	if (type == 1) {
		aWords[3] = 0xfff;
	} else if (type == 3) {
		aWords[3] = 0xff;
	} else {
		aWords[3] = 0x70 | (inst[6] >> 13);
	}
}

TInt TMidiSynth::NoteOn(TInt aChannel, TInt aKey, TInt aVelocity) {
	const TChannel& channel = iChannels[aChannel];
	TBool drum = aChannel == KDrums;
	if (drum && (aKey < 27 || aKey > 87))
		return KErrNone;
	const TUint16* map = KInstruments + (drum ? 0x300 + aKey * 6 : channel.iProgram * 6);
	const TUint16* inst = KInstruments + map[0];
	for (TInt i = 1; !drum && aKey > ((inst[0] >> 8) & 127) && i < 6; ++i)
		inst = KInstruments + map[i];
	if (inst == KInstruments)
		return KErrCorrupt;
	TInt index = iNext;
	for (TInt i = 0; i < KVoices && iVoices[index].iVelocity; ++i)
		index = (index + 1) % KVoices;
	TUint16* words = Append(drum ? 9 : 13, drum ? 0 : 9);
	if (!words)
		return KErrOverflow;
	iNext = (index + 1) % KVoices;
	TVoice& voice = iVoices[index];
	voice.iChannel = aChannel;
	voice.iKey = aKey;
	voice.iVelocity = drum ? 0 : aVelocity;
	voice.iHeld = EFalse;
	voice.iInstrument = inst;
	TInt key = drum ? (inst[0] & 127) : aKey;
	words[0] = (drum ? KEnd : 0) | 0x0800 | ((inst[1] & 15) << 7) | index;
	words[1] = (inst[1] & 0xe000) | Level(aVelocity, channel.iVolume) | ((inst[2] >> 8) & 0xf0);
	words[1] |= inst[1] < 0x4000 ? ((inst[2] >> 4) & 15) : 1;
	words[2] = Frequency(key, 0, drum ? 0 : iPitchCents) | ((inst[1] >> 4) & 3);
	words[3] = inst[2] & (inst[1] < 0x4000 ? 0x0f0f : 0x0fff);
	memcpy(words + 4, inst + 3, 4 * sizeof(TUint16));
	TInt pan = drum && !channel.iPanSet && aKey >= 35 && aKey <= 81 ? KDrumPan[aKey - 35] : channel.iPan;
	words[8] = BalancedPan(pan);
	if (!drum)
		Pitch(words + 9, index);
	return KErrNone;
}

TInt TMidiSynth::NoteOff(TInt aChannel, TInt aKey) {
	for (TInt i = 0; i < KVoices; ++i) {
		TVoice& voice = iVoices[i];
		if (!voice.iVelocity || voice.iHeld || voice.iChannel != aChannel || voice.iKey != aKey)
			continue;
		if (iChannels[aChannel].iSustain) {
			voice.iHeld = ETrue;
		} else {
			TUint16* words = Append(1, 0);
			if (!words)
				return KErrOverflow;
			words[0] = KEnd | i;
			voice.iVelocity = 0;
		}
		break;
	}
	return KErrNone;
}

TInt TMidiSynth::Update(TInt aChannel, TInt aControl, TInt& aVoice) {
	TBool mute = aChannel == KAllChannels && aControl == EVolume && !iMasterVolume;
	for (; aVoice < KVoices; ++aVoice) {
		TVoice& voice = iVoices[aVoice];
		// Released voices can still sound on the DSP after a repeat.
		if (!voice.iVelocity && !(mute && voice.iInstrument))
			continue;
		if (aChannel != KAllChannels && voice.iChannel != aChannel)
			continue;
		if (aControl == ESustain && !voice.iHeld)
			continue;
		TInt size = aControl == EPitchBend ? 4 : (aControl == EVolume || aControl == EPan ? 2 : 1);
		TUint16* words = Append(size, 0);
		if (!words)
			return KErrOverflow;
		if (aControl == EPitchBend) {
			Pitch(words, aVoice);
		} else if (aControl == EVolume) {
			Volume(words, aVoice);
			if (!voice.iVelocity)
				voice.iInstrument = NULL;
		} else if (aControl == EPan) {
			Pan(words, aVoice);
		} else {
			words[0] = KEnd | (aControl == EAllSoundOff ? 0x2000 : 0) | aVoice;
			voice.iVelocity = 0;
		}
	}
	if (aChannel != KAllChannels)
		aVoice = 0;
	return KErrNone;
}

TInt TMidiSynth::Event(TUint8 aStatus, TUint8 aFirst, TUint8 aSecond) {
	if (aStatus < 0x80 || aStatus >= 0xf0 || aFirst >= 128 || aSecond >= 128)
		return KErrArgument;
	TInt index = aStatus & 15;
	TChannel& channel = iChannels[index];
	switch (aStatus & 0xf0) {
		case 0x80:
			return NoteOff(index, aFirst);
		case 0x90:
			return aSecond ? NoteOn(index, aFirst, aSecond) : NoteOff(index, aFirst);
		case 0xb0:
			switch (aFirst) {
				case EVolume:
					channel.iVolume = aSecond;
					break;
				case EPan:
					channel.iPan = aSecond == 64 ? 64 : 127 - aSecond;
					channel.iPanSet = ETrue;
					break;
				case ESustain:
					channel.iSustain = aSecond >= 64;
					if (channel.iSustain)
						return KErrNone;
					break;
				case EAllSoundOff:
				case EAllNotesOff:
					break;
				default:
					return KErrNone;
			}
			return Update(index, aFirst, iUpdate);
		case 0xc0:
			channel.iProgram = aFirst;
			return KErrNone;
		case EPitchBend:
			channel.iBend = ((aSecond << 7) | aFirst) - 8192;
			return Update(index, EPitchBend, iUpdate);
	}
	return KErrNone;
}

void TMidiSynth::ReleaseFrame(TUint16* aFrame) {
	for (TInt i = 0; i < KVoices; ++i) {
		aFrame[i] = 0x2000 | i;
		aFrame[64 + i] = i;
	}
	aFrame[63] |= KEnd;
	aFrame[127] |= KEnd;
	aFrame[128] = KEmpty;
	aFrame[192] = KEmpty;
}
