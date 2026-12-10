#include <pmic.h>
#include "isi.h"

// Lights (resource 0x3A) as the N73 core ROM's SALightsService drives them for HWRM: the phone sends control
// requests (on, off, blink, on with the ambient light sensor) and intensity settings for a mask of targets; each
// intensity sub-block {id, 4, percent, FF} sets one target, and a target without one takes its default. The board has
// one display and one keypad light and no light sensor, so "on with the sensor" is plain on and the secondary targets
// are accepted and ignored. The responses carry 00 for success in their first data byte.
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

// Control request data: target mask, mode, three filler bytes, the sub-block count, the sub-blocks
const TInt KControlMaskOffset = 0;
const TInt KControlModeOffset = 1;
const TInt KControlCountOffset = 5;
const TInt KControlSubBlocksOffset = 6;
// Settings request data: a filler byte, the sub-block count, the sub-blocks
const TInt KSettingsCountOffset = 1;
const TInt KSettingsSubBlocksOffset = 2;

struct TLightTarget {
	TUint8 iMask;
	TUint8 iIntensitySubBlock;
	Pmic::TLight iLight;
};

static const TLightTarget KTargets[] = {
	{ 0x01, ESubBlockDisplayIntensity, Pmic::EDisplayLight },
	{ 0x02, ESubBlockKeypadIntensity, Pmic::EKeypadLight }
};
const TInt KTargetCount = sizeof(KTargets) / sizeof(KTargets[0]);

struct TLightState {
	TInt iDefaultIntensity;
	TInt iIntensity;
	TBool iBlinking;
};

class DLightsServer : public DBase, public MIsiServer {
public:
	DLightsServer();
	virtual void HandleRequest(const TIsiFrame& aRequest);
private:
	TInt Control(const TDesC8& aData);
	TInt WriteSettings(const TDesC8& aData);
	TBool DecodeSubBlocks(const TDesC8& aData, TInt aCount, TInt aOffset, TInt* aIntensities);
	static void BlinkTimerExpired(TAny* aServer);
	static void BlinkDfc(TAny* aServer);
	void StartBlink();
private:
	TLightState iStates[KTargetCount];
	NTimer iBlinkTimer;
	TDfc iBlinkDfc;
	TInt iBlinkOnMs;
	TInt iBlinkOffMs;
	TBool iBlinkLit;
};

DLightsServer::DLightsServer()
	: iBlinkTimer(BlinkTimerExpired, this),
	iBlinkDfc(BlinkDfc, this, IsiRouter::DfcQ(), 1) {
	for (TInt i = 0; i < KTargetCount; ++i)
		iStates[i].iDefaultIntensity = KDefaultIntensity;
}

// Intensities from the sub-blocks by target (0 where none) and the blink cycle; false when a sub-block runs past the
// data
TBool DLightsServer::DecodeSubBlocks(const TDesC8& aData, TInt aCount, TInt aOffset, TInt* aIntensities) {
	for (TInt i = 0; i < KTargetCount; ++i)
		aIntensities[i] = 0;
	for (TInt n = 0; n < aCount; ++n, aOffset += KSubBlockSize) {
		if (aOffset + KSubBlockSize > aData.Length())
			return EFalse;
		for (TInt i = 0; i < KTargetCount; ++i) {
			if (aData[aOffset] == KTargets[i].iIntensitySubBlock)
				aIntensities[i] = Min((TInt) aData[aOffset + 2], 100);
		}
		if (aData[aOffset] == ESubBlockBlinkCycle) {
			iBlinkOnMs = aData[aOffset + 2] * KBlinkUnitMs;
			iBlinkOffMs = aData[aOffset + 3] * KBlinkUnitMs;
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
	iBlinkOnMs = KDefaultBlinkMs;
	iBlinkOffMs = KDefaultBlinkMs;
	TInt intensities[KTargetCount];
	if (!DecodeSubBlocks(aData, aData[KControlCountOffset], KControlSubBlocksOffset, intensities))
		return ELightsFail;

	TBool blinking = EFalse;
	for (TInt i = 0; i < KTargetCount; ++i) {
		if ((mask & KTargets[i].iMask) == 0)
			continue;
		TLightState& state = iStates[i];
		TInt on = intensities[i] > 0 ? intensities[i] : state.iDefaultIntensity;
		state.iIntensity = mode == ELightsOff ? 0 : on;
		state.iBlinking = mode == ELightsBlink;
		Pmic::SetLight(KTargets[i].iLight, state.iIntensity);
		blinking |= state.iBlinking;
	}
	if (blinking)
		StartBlink();
	return ELightsOk;
}

TInt DLightsServer::WriteSettings(const TDesC8& aData) {
	if (aData.Length() < KSettingsSubBlocksOffset)
		return ELightsFail;
	TInt intensities[KTargetCount];
	if (!DecodeSubBlocks(aData, aData[KSettingsCountOffset], KSettingsSubBlocksOffset, intensities))
		return ELightsFail;
	for (TInt i = 0; i < KTargetCount; ++i) {
		if (intensities[i] > 0)
			iStates[i].iDefaultIntensity = intensities[i];
	}
	return ELightsOk;
}

void DLightsServer::StartBlink() {
	iBlinkLit = ETrue;
	iBlinkTimer.Cancel();
	iBlinkTimer.OneShot(NKern::TimerTicks(iBlinkOnMs));
}

void DLightsServer::BlinkTimerExpired(TAny* aServer) {
	static_cast<DLightsServer*>(aServer)->iBlinkDfc.Add();
}

// Toggles the blinking targets; stops when none blinks any more
void DLightsServer::BlinkDfc(TAny* aServer) {
	DLightsServer& server = *static_cast<DLightsServer*>(aServer);
	server.iBlinkLit = !server.iBlinkLit;
	TBool blinking = EFalse;
	for (TInt i = 0; i < KTargetCount; ++i) {
		const TLightState& state = server.iStates[i];
		if (!state.iBlinking)
			continue;
		Pmic::SetLight(KTargets[i].iLight, server.iBlinkLit ? state.iIntensity : 0);
		blinking = ETrue;
	}
	if (blinking)
		server.iBlinkTimer.OneShot(NKern::TimerTicks(server.iBlinkLit ? server.iBlinkOnMs : server.iBlinkOffMs));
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
	IsiRouter::Register(KResourceLights, server);
	return KErrNone;
}
