#include <e32hal.h>
#include <f32file.h>
#include <hal.h>
#include "hostlink.h"
#include "tap.h"

_LIT(KTestList, "z:\\tests\\tests.txt");
const TInt KMaxTestList = 1024;
const TInt KMaxTestName = 32;
const TInt KTestTimeoutUs = 120000000;
const TInt KBacklightPercent = 5;

static void DimBacklight() {
	TInt brightest;
	TInt r = HAL::Get(HAL::EDisplayBrightnessMax, brightest);
	if (r == KErrNone)
		r = HAL::Set(HAL::EDisplayBrightness, (brightest * KBacklightPercent + 99) / 100);
	if (r != KErrNone)
		Tap::Print("# cannot dim the backlight: %d\n", r);
}

static TInt ReadTestList(TDes8& aList) {
	RFs fs;
	TInt r = fs.Connect();
	if (r != KErrNone)
		return r;
	RFile file;
	r = file.Open(fs, KTestList, EFileRead);
	if (r == KErrNone) {
		r = file.Read(aList);
		if (r == KErrNone && aList.Length() == aList.MaxLength())
			r = KErrOverflow;
		file.Close();
	}
	fs.Close();
	return r;
}

static TInt CountTests(const TDesC8& aList) {
	TInt count = 0;
	for (TInt i = 0; i < aList.Length(); ++i) {
		if (aList[i] == '\n')
			++count;
	}
	return count;
}

static TBool RunTest(const TDesC& aName) {
	RProcess process;
	TInt r = process.Create(aName, KNullDesC);
	if (r != KErrNone) {
		Tap::Print("# cannot start the test: %d\n", r);
		return EFalse;
	}

	RTimer timer;
	r = timer.CreateLocal();
	if (r != KErrNone) {
		Tap::Print("# cannot create the timeout timer: %d\n", r);
		process.Kill(r);
		process.Close();
		return EFalse;
	}
	TRequestStatus exited;
	TRequestStatus expired;
	process.Logon(exited);
	timer.After(expired, KTestTimeoutUs);
	process.Resume();
	User::WaitForRequest(exited, expired);
	TBool timedOut = exited == KRequestPending;
	if (timedOut) {
		process.Kill(KErrTimedOut);
		User::WaitForRequest(exited);
		Tap::Print("# timed out\n");
	} else {
		timer.Cancel();
		User::WaitForRequest(expired);
	}
	timer.Close();

	TBool passed = !timedOut && process.ExitType() == EExitKill && process.ExitReason() == KTestPassed;
	if (process.ExitType() == EExitPanic) {
		TBuf8<KMaxExitCategoryName> category;
		category.Copy(process.ExitCategory());
		Tap::Print("# panic %S %d\n", &category, process.ExitReason());
	} else if (!passed && !timedOut) {
		Tap::Print("# exit reason %d\n", process.ExitReason());
	}
	process.Close();
	return passed;
}

static TInt AskToRun(const TDesC8& aName) {
	TBuf8<sizeof("RUN ") + KMaxTestName> command(_L8("RUN "));
	command.Append(aName);
	return HostLink::Run(reinterpret_cast<const char*>(command.PtrZ()));
}

// The last test of the plan is the power off, which only the host can report.
static void RunTests(const TDesC8& aList) {
	Tap::Print("TAP version 13\n1..%d\n", CountTests(aList) + 1);
	TInt number = 0;
	TPtrC8 rest(aList);
	for (TInt end = rest.Locate('\n'); end >= 0; end = rest.Locate('\n')) {
		TPtrC8 name = rest.Left(end);
		rest.Set(rest.Mid(end + 1));
		++number;
		TInt r = AskToRun(name);
		if (r == KErrNotSupported) {
			Tap::Print("ok %d - %S # SKIP not selected\n", number, &name);
			continue;
		}
		if (r != KErrNone) {
			Tap::Print("# no answer from the host: %d\nnot ok %d - %S\n", r, number, &name);
			continue;
		}
		TFileName file;
		file.Copy(name);
		Tap::Print("# Subtest: %S\n", &name);
		TBool passed = RunTest(file);
		Tap::Print("%sok %d - %S\n", passed ? "" : "not ", number, &name);
	}
}

GLDEF_C TInt E32Main() {
	DimBacklight();
	TBuf8<KMaxTestList> list;
	TInt r = ReadTestList(list);
	if (r == KErrNone)
		RunTests(list);
	else
		Tap::Print("Bail out! Cannot read the test list: %d\n", r);

	r = UserHal::SwitchOff();
	Tap::Print("Power off returned %d\n", r);
	return r;
}
