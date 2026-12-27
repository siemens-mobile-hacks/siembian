#ifndef __PMB8876_RTC_H__
#define __PMB8876_RTC_H__

#include <e32def.h>

// The 32-bit second counter and the alarm register of the RTC, which keep running and keep their values while the phone
// is off. What a counter value means and what the alarm register holds while no alarm is set is up to the board.
class Pmb8876Rtc {
public:
	// KErrNotReady without the 32 kHz clock, KErrCorrupt when the RTC lost its state and has to be started
	IMPORT_C static TInt Read(TUint32& aSeconds, TUint32& aAlarm);
	IMPORT_C static TInt Start(TUint32 aSeconds, TUint32 aAlarm);
	IMPORT_C static TInt SetSeconds(TUint32 aSeconds);
	IMPORT_C static TInt SetAlarm(TUint32 aAlarm);
	// The alarm also goes to the power management chip, which switches the phone on
	IMPORT_C static TInt SetPowerOnAlarm(TUint32 aAlarm);
};

#endif
