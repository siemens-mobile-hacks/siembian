#include <display_frame.h>
#include <notification_light.h>
#include <pmic.h>
#include "isi.h"

// E50 SALightsService maps the LedController HWRM target 0x10 to ISI bit 0x80.
// Secondary screen and keypad targets are ignored. Sensor mode uses the requested intensity.
const TUint8 KResourceLights = 0x3A;
const TInt KSubBlockSize = 4;
const TInt KDefaultIntensity = 100;
const TInt KDefaultBlinkMs = 500;
const TInt KBlinkUnitMs = 100;

enum TLightsMessage {
	ELightsSettingsWriteReq = 0x03,
	ELightsSettingsWriteResp = 0x04,
	ELightsControlReq = 0x05,
	ELightsControlResp = 0x06
};

enum TLightsMode {
	ELightsOn = 0x01,
	ELightsOff = 0x02,
	ELightsBlink = 0x04,
	ELightsOnWithSensor = 0x05
};

enum TLightsSubBlock {
	ESubBlockDisplayIntensity = 0x03,
	ESubBlockKeypadIntensity = 0x04,
	ESubBlockBlinkCycle = 0x06
};

enum TLightsResult {
	ELightsOk = 0x00,
	ELightsFail = 0x01
};

// Control request data: target mask, mode, custom target, two filler bytes, the sub-block count, the sub-blocks
const TInt KControlMaskOffset = 0;
const TInt KControlModeOffset = 1;
const TInt KControlCountOffset = 5;
const TInt KControlSubBlocksOffset = 6;
// Settings request data: a filler byte, the sub-block count, the sub-blocks
const TInt KSettingsCountOffset = 1;
const TInt KSettingsSubBlocksOffset = 2;

enum TLightMask {
	EDisplayMask = 0x01,
	EKeypadMask = 0x02,
	ENotificationMask = 0x80
};

struct TLightSettings {
	TInt iDisplay;
	TInt iKeypad;
	TInt iOnMs;
	TInt iOffMs;
};

class TLightState {
public:
	TLightState(TLightMask aMask);
	TInt Control(TUint8 aMode, TInt aIntensity, const TLightSettings& aSettings);
private:
	TInt Set(TBool aLit);
	static void Blink(TAny* aSelf);
public:
	TInt iDefaultIntensity;
private:
	TLightMask iMask;
	NTimer iTimer;
	TDfc iDfc;
	TInt iIntensity;
	TInt iOnTicks;
	TInt iOffTicks;
	TBool iLit;
};

TLightState::TLightState(TLightMask aMask)
	: iDefaultIntensity(KDefaultIntensity), iMask(aMask), iDfc(Blink, this, IsiRouter::DfcQ(), 1) {
}

TInt TLightState::Set(TBool aLit) {
	iLit = aLit;
	if (iMask == ENotificationMask)
		return BoardSetNotificationLight(aLit);
	TInt percent = aLit ? iIntensity : 0;
	if (iMask == EDisplayMask) {
		DisplayFrame::SetBacklight(percent);
		return KErrNone;
	}
	return Pmic::SetLight(Pmic::EKeypadLight, percent);
}

TInt TLightState::Control(TUint8 aMode, TInt aIntensity, const TLightSettings& aSettings) {
	iTimer.Cancel();
	iDfc.Cancel();
	iIntensity = aIntensity ? aIntensity : iDefaultIntensity;
	if (aMode != ELightsBlink)
		return Set(aMode != ELightsOff);

	iOnTicks = NKern::TimerTicks(aSettings.iOnMs);
	iOffTicks = NKern::TimerTicks(aSettings.iOffMs);
	TInt r = iTimer.OneShot(iOnTicks, iDfc);
	if (r != KErrNone)
		return r;
	r = Set(ETrue);
	if (r != KErrNone) {
		iTimer.Cancel();
		iDfc.Cancel();
	}
	return r;
}

void TLightState::Blink(TAny* aSelf) {
	TLightState& light = *static_cast<TLightState*>(aSelf);
	if (light.Set(!light.iLit) != KErrNone)
		return;
	TInt ticks = light.iLit ? light.iOnTicks : light.iOffTicks;
	if (light.iTimer.Again(ticks) == KErrArgument)
		light.iTimer.OneShot(ticks, light.iDfc);
}

class DLightsServer : public DBase, public MIsiServer {
public:
	DLightsServer() : iDisplay(EDisplayMask), iKeypad(EKeypadMask), iNotification(ENotificationMask) {
	}
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	TInt Control(const TDesC8& aData);
	TInt WriteSettings(const TDesC8& aData);
private:
	TLightState iDisplay;
	TLightState iKeypad;
	TLightState iNotification;
};

static TBool DecodeSubBlocks(const TDesC8& aData, TInt aCount, TInt aOffset, TLightSettings& aSettings) {
	aSettings.iDisplay = 0;
	aSettings.iKeypad = 0;
	aSettings.iOnMs = KDefaultBlinkMs;
	aSettings.iOffMs = KDefaultBlinkMs;
	for (TInt n = 0; n < aCount; ++n, aOffset += KSubBlockSize) {
		if (aOffset + KSubBlockSize > aData.Length() || aData[aOffset + 1] != KSubBlockSize)
			return EFalse;
		TInt value = aData[aOffset + 2];
		switch (aData[aOffset]) {
			case ESubBlockDisplayIntensity:
				aSettings.iDisplay = Min(value, 100);
				break;
			case ESubBlockKeypadIntensity:
				aSettings.iKeypad = Min(value, 100);
				break;
			case ESubBlockBlinkCycle:
				aSettings.iOnMs = value * KBlinkUnitMs;
				aSettings.iOffMs = aData[aOffset + 3] * KBlinkUnitMs;
				break;
		}
	}
	return ETrue;
}

TInt DLightsServer::Control(const TDesC8& aData) {
	if (aData.Length() < KControlSubBlocksOffset)
		return ELightsFail;
	TUint8 mask = aData[KControlMaskOffset];
	TUint8 mode = aData[KControlModeOffset];
	if (mode != ELightsOn && mode != ELightsOff && mode != ELightsBlink && mode != ELightsOnWithSensor)
		return ELightsFail;
	TLightSettings settings;
	if (!DecodeSubBlocks(aData, aData[KControlCountOffset], KControlSubBlocksOffset, settings))
		return ELightsFail;
	if (mode == ELightsBlink && (!settings.iOnMs || !settings.iOffMs))
		return ELightsFail;

	TInt result = ELightsOk;
	if ((mask & EDisplayMask) && iDisplay.Control(mode, settings.iDisplay, settings) != KErrNone)
		result = ELightsFail;
	if ((mask & EKeypadMask) && iKeypad.Control(mode, settings.iKeypad, settings) != KErrNone)
		result = ELightsFail;
	if ((mask & ENotificationMask) && iNotification.Control(mode, 0, settings) != KErrNone)
		result = ELightsFail;
	return result;
}

TInt DLightsServer::WriteSettings(const TDesC8& aData) {
	if (aData.Length() < KSettingsSubBlocksOffset)
		return ELightsFail;
	TLightSettings settings;
	if (!DecodeSubBlocks(aData, aData[KSettingsCountOffset], KSettingsSubBlocksOffset, settings))
		return ELightsFail;
	if (settings.iDisplay)
		iDisplay.iDefaultIntensity = settings.iDisplay;
	if (settings.iKeypad)
		iKeypad.iDefaultIntensity = settings.iKeypad;
	return ELightsOk;
}

void DLightsServer::HandleRequest(const TIsiFrame& aRequest) {
	TPtrC8 data(aRequest.iData + EIsiData, aRequest.iLength - EIsiData);
	TBuf8<2> reply;
	reply.SetLength(reply.MaxLength());
	reply.FillZ();
	switch (aRequest.iData[EIsiMessage]) {
		case ELightsControlReq:
			reply[0] = Control(data);
			IsiRouter::Reply(aRequest, ELightsControlResp, reply);
			break;
		case ELightsSettingsWriteReq:
			reply[0] = WriteSettings(data);
			IsiRouter::Reply(aRequest, ELightsSettingsWriteResp, reply);
			break;
		default:
			IsiRouter::NotIdentified(aRequest);
			break;
	}
}

TInt LightsStart() {
	DLightsServer* server = new DLightsServer;
	if (server == NULL)
		return KErrNoMemory;
	TInt r = BoardSetNotificationLight(EFalse);
	if (r != KErrNone)
		Kern::Printf("Notification light init failed %d", r);
	IsiRouter::Register(KResourceLights, server);
	return KErrNone;
}
