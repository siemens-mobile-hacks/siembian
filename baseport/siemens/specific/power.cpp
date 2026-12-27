#include <kernel/kernel.h>
#include <kernel/kpower.h>
#include <pasic.h>
#include <accessory.h>
#include <battery.h>
#include <systempower.h>
#include <siemens_board.h>

static TUint32 PowerOffPending;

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
// reads any error from it as a test boot and does not start the shell. The supply information comes from the battery
// gauge and the accessory detection; there is no backup battery.
NONSHARABLE_CLASS(DSiemensPowerHal) : public DPowerHal {
public:
	DSiemensPowerHal();
	virtual TInt PowerHalFunction(TInt aFunction, TAny* a1, TAny* a2);
};

DSiemensPowerHal::DSiemensPowerHal() {
	Register();
}

static TInt GetSupplyInfo(TDes8& aInfo) {
	TBatteryInfo battery;
	Battery::GetState(battery);
	TSupplyInfoV1 info;
	memclr(&info, sizeof(info));
	info.iMainBatteryStatus = battery.iLow ? ELow : EGood;
	info.iMainBatteryMilliVolts = battery.iMilliVolts;
	info.iBackupBatteryStatus = EZero;
	info.iExternalPowerPresent = PhyWas::State().iChargerPresent;
	Kern::InfoCopy(aInfo, reinterpret_cast<const TUint8*>(&info), sizeof(info));
	return KErrNone;
}

TInt DSiemensPowerHal::PowerHalFunction(TInt aFunction, TAny* a1, TAny* /*a2*/) {
	switch (aFunction) {
		case EPowerHalTestBootSequence:
			return EFalse;
		case EPowerHalSupplyInfo:
			return GetSupplyInfo(*static_cast<TDes8*>(a1));
		default:
			return KErrNotSupported;
	}
}

DSiemensPowerController::DSiemensPowerController() {
	Register();
}

void DSiemensPowerController::CpuIdle() {
	Arch::TheAsic()->Idle();
}

EXPORT_C void SystemPower::SetPowerOffPending(TBool aPending) {
	__e32_atomic_swp_ord32(&PowerOffPending, aPending);
}

void DSiemensPowerController::EnableWakeupEvents() {
	if (__e32_atomic_swp_ord32(&PowerOffPending, 0) && iTargetState == EPwStandby)
		iTargetState = EPwOff;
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

static void SwitchOff(SiemensBoard* aBoard) {
	TInt r = Pasic::PowerOff();
	if (r != KErrNone)
		Kern::Printf("PASIC: power off failed (%d)", r);
	aBoard->StartTerminalWatchdog();
}

// Standby is not implemented yet: it returns as if a wake-up event came at once
void DSiemensPowerController::PowerDown(TTimeK aWakeupTime) {
	SiemensBoard* board = static_cast<SiemensBoard*>(Arch::TheAsic());
	switch (iTargetState) {
		case EPwOff:
			if (aWakeupTime != 0)
				SetPowerOnAlarm(board, aWakeupTime);
			SwitchOff(board);
			break;
		case EPwRestart: {
			TInt r = Pasic::SetWatchdogTimeout(12);
			if (r != KErrNone)
				Kern::Printf("PASIC: watchdog extension failed (%d)", r);
			board->RequestRestart();
			break;
		}
		default:
			return;
	}
	for (;;)
		NKern::Sleep(KMaxTInt);
}

static void LogTurnoffReason() {
	TPasicTurnoffReason reason;
	TInt r = Pasic::ReadTurnoffReason(reason);
	if (r != KErrNone) {
		Kern::Printf("PASIC: cannot read previous shutdown reason (%d)", r);
		return;
	}
	const char* name;
	switch (reason) {
		case EPasicWatchdogMaxTime: name = "watchdog timeout"; break;
		case EPasicWatchdogMinTime: name = "watchdog triggered too early"; break;
		case EPasicShutdownByRegister: name = "software power off"; break;
		case EPasicUndervoltageVbatt: name = "VBAT undervoltage"; break;
		case EPasicOvervoltageVbatt: name = "VBAT overvoltage"; break;
		case EPasicUndervoltageReg1: name = "REG1 undervoltage"; break;
		case EPasicUndervoltageReg2a: name = "REG2A undervoltage"; break;
		case EPasicUndervoltageReg3: name = "REG3 undervoltage"; break;
		default: name = "no reason stored"; break;
	}
	Kern::Printf("PASIC: previous shutdown: %s", name);
}

DECLARE_STANDARD_EXTENSION() {
	LogTurnoffReason();
	SiemensBoard* board = static_cast<SiemensBoard*>(Arch::TheAsic());
	if (!board->iStartRequested) {
		Kern::Printf("Siemens: switching off before startup");
		SwitchOff(board);
		for (;;)
			NKern::Sleep(KMaxTInt);
	}
	if (new DSiemensPowerHal == NULL)
		return KErrNoMemory;
	return new DSiemensPowerController ? KErrNone : KErrNoMemory;
}
