#include <e32rom.h>
#include <e32svr.h>
#include "d_rtc.h"
#include "isichannel.h"
#include "tap.h"

const TInt KChannel = 21;
const TUint8 KResourceTime = 0x19;
const TUint8 KTimeReadReq = 0x0A;
const TUint8 KTimeReadResp = 0x0B;
const TInt KIntervalSeconds = 2;
const TInt KDaysAhead = 400;

_LIT8(KRtcStateQuery, "\x00\x00");
_LIT8(KTimeIsSet, "\x01\x01\x04\x04\x01\x00");

static TInt HomeSeconds() {
	TTime now;
	now.HomeTime();
	return TInt((now.Int64() - TTime(TDateTime(2000, EJanuary, 0, 0, 0, 0, 0)).Int64()) / 1000000);
}

static void CheckRtc(RRtcTest& aRtc, const char* aName) {
	TInt rtc = 0;
	TInt r = aRtc.Seconds(rtc);
	TInt difference = rtc - HomeSeconds();
	Tap::Check(r == KErrNone && Abs(difference) <= 1, aName);
	if (r != KErrNone || Abs(difference) > 1)
		Tap::Print("    # result %d, the clock differs by %d s\n", r, difference);
}

// Without the time of the RTC the kernel starts from the build time of the ROM and writes it to the RTC. The test image
// has a build time in the past.
static void TestStartTime() {
	const TRomHeader* rom = reinterpret_cast<const TRomHeader*>(UserSvr::RomHeaderAddress());
	TTime now;
	now.HomeTime();
	TInt days = now.DaysFrom(TTime(rom->iTime)).Int();
	Tap::Check(days > 0, "the system does not start from the build time of the ROM");
	if (days <= 0)
		Tap::Print("    # expected a later day, received %d days after it\n", days);
}

static TInt MoveHomeTime(TInt aDays) {
	TTime time;
	time.HomeTime();
	return User::SetHomeTime(time + TTimeIntervalDays(aDays));
}

static void PrintBytes(const TDesC8& aData) {
	Tap::Print("    # received");
	for (TInt i = 0; i < aData.Length(); ++i)
		Tap::Print(" %02x", aData[i]);
	Tap::Print("\n");
}

static void TestTimeService() {
	RIsiChannel channel;
	TInt r = channel.Open(KChannel);
	Tap::Equal(r, KErrNone, "open a channel to the time service");
	if (r != KErrNone)
		return;
	TBuf8<64> reply;
	Tap::Equal(channel.Ask(KResourceTime, 1, KTimeReadReq, KRtcStateQuery, reply), KErrNone, "ask for the time state");
	TBool isSet = reply.Length() > EIsiData && reply[EIsiMessage] == KTimeReadResp && reply.Mid(EIsiData) == KTimeIsSet;
	Tap::Check(isSet, "the time is set");
	if (!isSet)
		PrintBytes(reply);
	channel.Close();
}

static void TestAbsoluteTimer() {
	RTimer timer;
	timer.CreateLocal();
	TTime due;
	due.HomeTime();
	due += TTimeIntervalSeconds(KIntervalSeconds);
	TRequestStatus status;
	timer.At(status, due);
	User::WaitForRequest(status);
	TTime now;
	now.HomeTime();
	TInt64 lateUs = now.Int64() - due.Int64();
	Tap::Check(status == KErrNone && lateUs >= 0 && lateUs < 1000000, "an alarm comes at its time");
	if (status != KErrNone || lateUs < 0 || lateUs >= 1000000)
		Tap::Print("    # result %d, %d us late\n", status.Int(), TInt(lateUs));
	timer.Close();
}

GLDEF_C TInt E32Main() {
	TInt r = User::LoadLogicalDevice(_L("d_rtc"));
	Tap::Check(r == KErrNone || r == KErrAlreadyExists, "load the driver");
	RRtcTest rtc;
	r = rtc.Open();
	Tap::Equal(r, KErrNone, "open the driver");
	if (r != KErrNone)
		return Tap::Finish();

	TestStartTime();
	CheckRtc(rtc, "the system and the clock have the same time");
	Tap::Equal(MoveHomeTime(KDaysAhead), KErrNone, "set the time");
	CheckRtc(rtc, "the clock takes the new time");
	User::After(KIntervalSeconds * 1000000);
	CheckRtc(rtc, "the clock runs after the change");
	TestTimeService();
	TestAbsoluteTimer();
	Tap::Equal(MoveHomeTime(-KDaysAhead), KErrNone, "set the time back");
	CheckRtc(rtc, "the clock takes an earlier time");
	rtc.Close();
	return Tap::Finish();
}
