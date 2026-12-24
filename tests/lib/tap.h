#ifndef __TAP_H__
#define __TAP_H__

#include <e32std.h>

// One low-level test is one process. Its checks form a TAP subtest, which the runner numbers.
class Tap {
public:
	static void Check(TBool aPassed, const char* aName);
	static void Equal(TInt aActual, TInt aExpected, const char* aName);
	static TInt Finish();
	static void Print(const char* aFormat, ...);
private:
	static TInt iChecks;
	static TInt iFailures;
};

#endif
