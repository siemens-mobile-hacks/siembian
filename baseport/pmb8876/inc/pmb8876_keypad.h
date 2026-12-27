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

// Provided by the board
TInt KeypadBoardCreate(const TKeypadMatrix*& aMatrix);
// The board's other keys, such as a slider, report only while the keyboard is on
void KeypadBoardStateChanged(TBool aOn);
// The functions of the keyboard HAL group that the keypad driver does not know
TInt KeypadBoardHalFunction(TInt aFunction, TAny* a1, TAny* a2);

#endif
