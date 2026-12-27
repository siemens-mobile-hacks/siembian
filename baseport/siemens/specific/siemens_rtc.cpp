#include <kernel/kernel.h>
#include <pmb8876_rtc.h>
#include <realtimeclock.h>
#include <siemens_board.h>

// The RTC counts Unix seconds like the phone firmware, so the time survives switching between the two systems; the
// firmware also marks in the alarm register whether the time was ever set
const TUint32 KUnixTo2000 = 946684800;
const TUint32 KDefaultTime = 1138665600;
const TUint32 KAlarmTimeNeverSet = 0xFFFFADAD;
const TUint32 KAlarmTimeSet = 0xFFFFAD00;

EXPORT_C TBool RealTimeClock::IsTimeSet() {
	TUint32 seconds;
	TUint32 alarm;
	return Pmb8876Rtc::Read(seconds, alarm) == KErrNone && alarm != KAlarmTimeNeverSet;
}

TInt SiemensBoard::SystemTimeInSecondsFrom2000(TInt& aTime) {
	TUint32 seconds;
	TUint32 alarm;
	TInt r = Pmb8876Rtc::Read(seconds, alarm);
	if (r == KErrCorrupt) {
		seconds = KDefaultTime;
		r = Pmb8876Rtc::Start(seconds, KAlarmTimeNeverSet);
	}
	if (r == KErrNone)
		aTime = seconds - KUnixTo2000;
	return r;
}

TInt SiemensBoard::SetSystemTimeInSecondsFrom2000(TInt aTime) {
	TInt r = Pmb8876Rtc::SetSeconds(aTime + KUnixTo2000);
	if (r == KErrNone && !RealTimeClock::IsTimeSet())
		r = Pmb8876Rtc::SetAlarm(KAlarmTimeSet);
	return r;
}

// The firmware refuses an alarm while the time was never set
TInt SiemensBoard::SetPowerOnAlarm(TInt aSecondsFrom2000) {
	if (!RealTimeClock::IsTimeSet())
		return KErrNotReady;
	return Pmb8876Rtc::SetPowerOnAlarm(aSecondsFrom2000 + KUnixTo2000);
}
