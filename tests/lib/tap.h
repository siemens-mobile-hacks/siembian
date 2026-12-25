#ifndef __TAP_H__
#define __TAP_H__

#include <e32std.h>

// The exit reason of a test that reached Tap::Finish without a failed check. An early exit gives another one.
const TInt KTestPassed = 1;

// One test is one process. Its checks form a TAP subtest, which the runner numbers.
class Tap {
public:
	static void Check(TBool aPassed, const char* aName);
	static void Equal(TInt aActual, TInt aExpected, const char* aName);
	static void Equal(const TDesC8& aActual, const TDesC8& aExpected, const char* aName);
	static void InRange(TInt aActual, TInt aLowest, TInt aHighest, const char* aName);
	static void Skip(const char* aName, const char* aReason);
	static TInt Finish();
	static void Print(const char* aFormat, ...);
private:
	static TInt iChecks;
	static TInt iFailures;
};

#endif
