#include "tap.h"
#include <e32debug.h>

const TInt KMaxLine = 256;

TInt Tap::iChecks;
TInt Tap::iFailures;

void Tap::Print(const char* aFormat, ...) {
	VA_LIST list;
	VA_START(list, aFormat);
	TBuf8<KMaxLine> line;
	line.FormatList(TPtrC8(reinterpret_cast<const TUint8*>(aFormat)), list);
	VA_END(list);
	RDebug::RawPrint(line);
}

void Tap::Check(TBool aPassed, const char* aName) {
	++iChecks;
	if (!aPassed)
		++iFailures;
	Print("    %sok %d - %s\n", aPassed ? "" : "not ", iChecks, aName);
}

void Tap::Equal(TInt aActual, TInt aExpected, const char* aName) {
	Check(aActual == aExpected, aName);
	if (aActual != aExpected)
		Print("    # expected %d, received %d\n", aExpected, aActual);
}

static void PrintBytes(const char* aTitle, const TDesC8& aData) {
	Tap::Print("    # %s", aTitle);
	for (TInt i = 0; i < aData.Length(); ++i)
		Tap::Print(" %02x", aData[i]);
	Tap::Print("\n");
}

void Tap::Equal(const TDesC8& aActual, const TDesC8& aExpected, const char* aName) {
	Check(aActual == aExpected, aName);
	if (aActual != aExpected) {
		PrintBytes("expected", aExpected);
		PrintBytes("received", aActual);
	}
}

void Tap::InRange(TInt aActual, TInt aLowest, TInt aHighest, const char* aName) {
	TBool passed = aActual >= aLowest && aActual <= aHighest;
	Check(passed, aName);
	if (!passed)
		Print("    # expected %d to %d, received %d\n", aLowest, aHighest, aActual);
}

void Tap::Skip(const char* aName, const char* aReason) {
	Print("    ok %d - %s # SKIP %s\n", ++iChecks, aName, aReason);
}

TInt Tap::Finish() {
	Print("    1..%d\n", iChecks);
	return iFailures ? KErrGeneral : KTestPassed;
}
