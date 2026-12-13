#include <realtimeclock.h>
#include "pmb8876_priv.h"

// The RTC counts Unix seconds like the phone firmware, so the time survives switching between the two systems; the
// firmware also marks in RTC_ALARM whether the time was ever set
const TUint32 KRtcUnixTo2000 = 946684800;
const TUint32 KRtcDefaultTime = 1138665600;
const TUint32 KRtcAlarmTimeNeverSet = 0xFFFFADAD;
const TUint32 KRtcAlarmTimeSet = 0xFFFFAD00;
const TUint32 KRtcT14ReloadOneSecond = 0xF000;
const TUint32 KRtcIfEnable = 0xAA;
const TUint32 KRtcAccessSettleNs = 62000;
const TUint32 KRtcOscillatorStartUs = 700000;

static NFastMutex RtcLock;

static TBool RtcOscillatorReady() {
	const TUint32 enabled = RTC_CTRL_PU32K | RTC_CTRL_CLK32KEN;
	return (RTC_CTRL & (enabled | RTC_CTRL_RTCBAD)) == enabled;
}

// After a supply loss the 32 kHz oscillator needs 700 ms before its clock may be enabled
static void RtcStartOscillator() {
	if (RtcOscillatorReady())
		return;
	RTC_CTRL = RTC_CTRL_PU32K;
	static_cast<Pmb8876Assp*>(Arch::TheAsic())->WaitForRtcOscillator(KRtcOscillatorStartUs);
	RTC_CTRL |= RTC_CTRL_CLK32KEN;
}

static TBool RtcSelectClock() {
	RTC_CTRL |= RTC_CTRL_CLK_SEL;
	Kern::NanoWait(KRtcAccessSettleNs);
	return (RTC_CON & RTC_CON_ACCPOS) != 0;
}

static TBool RtcOpen() {
	SCU_RTCIF = KRtcIfEnable;
	RtcStartOscillator();
	return RtcSelectClock();
}

static void RtcClose() {
	RTC_CTRL &= ~RTC_CTRL_CLK_SEL;
	SCU_RTCIF = 0;
}

TBool Pmb8876RtcAlarmStartup() {
	SCU_RTCIF = KRtcIfEnable;
	TUint32 control = RTC_CTRL;
	TUint32 alarm = RTC_CTRL_RTCOUTEN | RTC_CTRL_RTCINT;
	if ((control & (alarm | RTC_CTRL_RTCBAD)) != alarm) {
		SCU_RTCIF = 0;
		return EFalse;
	}
	TBool pending = RtcOpen() && (RTC_ISNC & RTC_ISNC_ALARMIR);
	if (pending) {
		RTC_ISNC = 0;
		RTC_ISNRC = RTC_ISNRC_ALARM;
		RTC_CTRL |= RTC_CTRL_CLR_RTCINT;
	}
	RtcClose();
	return pending;
}

static TBool RtcIsCounting() {
	if (RTC_CTRL & RTC_CTRL_RTCBAD)
		return EFalse;
	if ((RTC_CON & RTC_CON_RUN) == 0)
		return EFalse;
	return (RTC_T14 & RTC_T14_REL) == KRtcT14ReloadOneSecond;
}

EXPORT_C TBool RealTimeClock::IsTimeSet() {
	NKern::FMWait(&RtcLock);
	SCU_RTCIF = KRtcIfEnable;
	TBool valid = EFalse;
	if ((RTC_CLC & MOD_CLC_DISS) == 0 && RtcOscillatorReady()) {
		valid = RtcSelectClock() && RtcIsCounting() && RTC_ALARM != KRtcAlarmTimeNeverSet;
		RtcClose();
	} else {
		SCU_RTCIF = 0;
	}
	NKern::FMSignal(&RtcLock);
	return valid;
}

static void RtcInitialiseCounter(TUint32 aUnixTime) {
	RTC_CON &= ~RTC_CON_RUN;
	RTC_CON = RTC_CON_PRE;
	RTC_T14 = (KRtcT14ReloadOneSecond << RTC_T14_CNT_SHIFT) | KRtcT14ReloadOneSecond;
	RTC_CNT = aUnixTime;
	RTC_REL = 0;
	RTC_ALARM = KRtcAlarmTimeNeverSet;
	RTC_ISNC = 0;
	RTC_ISNRC = 0;
	RTC_CTRL |= RTC_CTRL_CLR_RTCBAD | RTC_CTRL_CLR_RTCINT;
	RTC_CON |= RTC_CON_RUN;
}

static TUint32 RtcReadCounter() {
	RTC_CON &= ~RTC_CON_RUN;
	TUint32 unixTime = RTC_CNT;
	RTC_CON |= RTC_CON_RUN;
	return unixTime;
}

// The kernel's default handler ignores the RTC after a cold start and sets it to the ROM build time, but the phone
// always starts cold and its RTC keeps the time while it is off
TInt Pmb8876RtcInitialTime() {
	TInt seconds;
	if (Arch::TheAsic()->SystemTimeInSecondsFrom2000(seconds) != KErrNone)
		return KErrCorrupt;
	return seconds;
}

EXPORT_C TInt Pmb8876Assp::SystemTimeInSecondsFrom2000(TInt& aTime) {
	NKern::FMWait(&RtcLock);
	TInt r = KErrNone;
	if (RtcOpen()) {
		if (!RtcIsCounting())
			RtcInitialiseCounter(KRtcDefaultTime);
		aTime = RtcReadCounter() - KRtcUnixTo2000;
	} else {
		r = KErrNotReady;
	}
	RtcClose();
	NKern::FMSignal(&RtcLock);
	return r;
}

// RTCOUTEN passes the alarm interrupt to the power management chip, which switches the phone on; the firmware refuses
// an alarm while the time was never set
EXPORT_C TInt Pmb8876Assp::SetPowerOnAlarm(TInt aSecondsFrom2000) {
	NKern::FMWait(&RtcLock);
	TInt r = KErrNone;
	if (!RtcOpen()) {
		r = KErrNotReady;
	} else if (RTC_ALARM == KRtcAlarmTimeNeverSet) {
		r = KErrNotReady;
	} else {
		RTC_ALARM = aSecondsFrom2000 + KRtcUnixTo2000;
		RTC_ISNRC |= RTC_ISNRC_ALARM;
		RTC_CTRL |= RTC_CTRL_RTCOUTEN | RTC_CTRL_CLR_RTCINT;
		RTC_ISNC = RTC_ISNC_ALARMIE;
	}
	RtcClose();
	NKern::FMSignal(&RtcLock);
	return r;
}

EXPORT_C TInt Pmb8876Assp::SetSystemTimeInSecondsFrom2000(TInt aTime) {
	NKern::FMWait(&RtcLock);
	TInt r = KErrNone;
	if (RtcOpen()) {
		RTC_CON &= ~RTC_CON_RUN;
		RTC_CNT = aTime + KRtcUnixTo2000;
		RTC_CON |= RTC_CON_RUN;
		if (RTC_ALARM == KRtcAlarmTimeNeverSet)
			RTC_ALARM = KRtcAlarmTimeSet;
	} else {
		r = KErrNotReady;
	}
	RtcClose();
	NKern::FMSignal(&RtcLock);
	return r;
}
