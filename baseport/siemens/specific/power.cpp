#include <kernel/kernel.h>
#include <kernel/kpower.h>
#include <pmic.h>
#include <siemens_board.h>

NONSHARABLE_CLASS(DSiemensPowerController) : public DPowerController {
public:
	DSiemensPowerController();
	virtual void CpuIdle();
	virtual void EnableWakeupEvents();
	virtual void DisableWakeupEvents();
	virtual void AbsoluteTimerExpired();
	virtual void PowerDown(TTimeK aWakeupTime);
};

// With a power controller the kernel passes the power HAL group to the registered power HAL; the text window server
// reads any error from it as a test boot and does not start the shell
NONSHARABLE_CLASS(DSiemensPowerHal) : public DPowerHal {
public:
	DSiemensPowerHal();
	virtual TInt PowerHalFunction(TInt aFunction, TAny* a1, TAny* a2);
};

DSiemensPowerHal::DSiemensPowerHal() {
	Register();
}

TInt DSiemensPowerHal::PowerHalFunction(TInt aFunction, TAny* /*a1*/, TAny* /*a2*/) {
	if (aFunction == EPowerHalTestBootSequence)
		return EFalse;
	return KErrNotSupported;
}

DSiemensPowerController::DSiemensPowerController() {
	Register();
}

void DSiemensPowerController::CpuIdle() {
	Arch::TheAsic()->Idle();
}

void DSiemensPowerController::EnableWakeupEvents() {
}

void DSiemensPowerController::DisableWakeupEvents() {
}

void DSiemensPowerController::AbsoluteTimerExpired() {
}

static void SetPowerOnAlarm(SiemensBoard* aBoard, TTimeK aWakeupTime) {
	TInt now;
	if (aBoard->SystemTimeInSecondsFrom2000(now) != KErrNone)
		return;
	TInt64 delaySeconds = (aWakeupTime - Kern::SystemTime()) / 1000000;
	if (delaySeconds > 0 && delaySeconds < KMaxTInt - now)
		aBoard->SetPowerOnAlarm(now + (TInt) delaySeconds);
}

// Standby is not implemented yet: it returns as if a wake-up event came at once
void DSiemensPowerController::PowerDown(TTimeK aWakeupTime) {
	SiemensBoard* board = static_cast<SiemensBoard*>(Arch::TheAsic());
	switch (iTargetState) {
		case EPwOff:
			if (aWakeupTime != 0)
				SetPowerOnAlarm(board, aWakeupTime);
			Pmic::PowerOff();
			board->StartTerminalWatchdog();
			break;
		case EPwRestart:
			board->RequestRestart();
			break;
		default:
			return;
	}
	for (;;)
		NKern::Sleep(KMaxTInt);
}

DECLARE_STANDARD_EXTENSION() {
	if (new DSiemensPowerHal == NULL)
		return KErrNoMemory;
	return new DSiemensPowerController ? KErrNone : KErrNoMemory;
}
