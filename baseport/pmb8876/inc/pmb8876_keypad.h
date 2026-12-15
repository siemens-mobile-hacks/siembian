#ifndef __PMB8876_KEYPAD_H__
#define __PMB8876_KEYPAD_H__

#include <e32def.h>

// iKeyMap has a row of iInputCount scan codes for each scanned column and a last row for the keys wired to
// ground, which show in every column
struct TKeypadMatrix {
	TInt iInputCount;
	const TInt* iColumns;
	TInt iColumnCount;
	const TUint8* iKeyMap;
	TInt iDeviceKeys;
	TInt iAppsKeys;
};

const TKeypadMatrix& KeypadBoardSetUp(TInt& aSliderOpenPin);

#endif
