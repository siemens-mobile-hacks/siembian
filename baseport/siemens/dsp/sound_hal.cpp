#include <kernel/kernel.h>
#include <pmb8876_dsp.h>
#include <siemens_board.h>
#include <siemens_eeprom.h>
#include <pasic.h>
#include "sound_hal.h"

struct TClickSettings {
	TUint8 iGain;
	TUint8 iLevel;
	TUint8 iModulation;
	TUint8 iDuration;
};

static TClickSettings TheClick = { 0x22, 1, 3, 7 };
static TBool TheEnabled;
static TBool TheOverride;
static TBool TheLoud = ETrue;

static void ReadClickSettings() {
	TBuf8<8> block;
	TInt version;
	if (SiemensEeprom::ReadBlock(0x8c, block, version) != KErrNone)
		return;
	TClickSettings settings = TheClick;
	if (version == 0 && block.Length() == 8) {
		settings.iGain = block[4];
		settings.iModulation = block[5] >> 5;
		settings.iDuration = block[6];
	} else if (version == 1 && block.Length() == 5) {
		settings.iGain = block[0];
		settings.iLevel = block[1];
		settings.iModulation = block[2];
		settings.iDuration = block[3];
	} else {
		return;
	}
	if (settings.iGain < 58 && settings.iLevel < 4 && settings.iModulation < 4 && settings.iDuration < 32)
		TheClick = settings;
}

static TInt SoundHal(TAny* /*aPtr*/, TInt aFunction, TAny* aValue, TAny* /*a2*/) {
	TInt result;
	switch (aFunction) {
		case KSoundHalSpeakerRateHz:
			return DspSpeakerRateHz();
		case ESoundHalSetKeyClickEnabled:
		case ESoundHalSetKeyClickOverridden:
		case ESoundHalSetKeyClickLoud:
			if (!Kern::CurrentThreadHasCapability(ECapabilityWriteDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Key click settings")))
				return KErrPermissionDenied;
			if (aFunction == ESoundHalSetKeyClickEnabled) {
				TheEnabled = aValue != NULL;
			} else if (aFunction == ESoundHalSetKeyClickOverridden) {
				TheOverride = aValue != NULL;
			} else {
				TheLoud = aValue != NULL;
			}
			return KErrNone;
		case ESoundHalKeyClickEnabled:
			result = TheEnabled;
			break;
		case ESoundHalKeyClickOverridden:
			result = TheOverride;
			break;
		case ESoundHalKeyClickLoud:
			result = TheLoud;
			break;
		case ESoundHalKeyClickVolumeMax:
			result = 1;
			break;
		case ESoundHalKeyClick: {
			if (!TheEnabled || TheOverride)
				return KErrNone;
			TInt gain = TheLoud ? TheClick.iGain : Min(57, TheClick.iGain + 6);
			return Pasic::KeyClick(gain, TheClick.iLevel, TheClick.iModulation, TheClick.iDuration);
		}
		default:
			return KErrNotSupported;
	}
	if (aValue)
		kumemput32(aValue, &result, sizeof(result));
	return KErrNone;
}

DECLARE_STANDARD_EXTENSION() {
	TInt hwid = static_cast<SiemensBoard*>(Arch::TheAsic())->iHwid;
	if (hwid != KHwidEl71 && hwid != KHwidE71)
		return DspInit();
	ReadClickSettings();
	TInt r = Kern::AddHalEntry(EHalGroupSound, SoundHal, NULL);
	if (r != KErrNone)
		return r;
	r = DspInit();
	if (r != KErrNone)
		Kern::RemoveHalEntry(EHalGroupSound);
	return r;
}
