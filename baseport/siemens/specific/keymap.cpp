#include <k32keys.h>

#define ARRAY_LENGTH(array) (sizeof(array) / sizeof(array[0]))

static const SScanCodeBlock KScanCodeBlocks[] = {
	{EStdKeyBackspace, EStdKeyBackspace},
	{EStdKeyLeftArrow, EStdKeyDownArrow},
	{'0', '9'},
	{EStdKeyHash, EStdKeyHash},
	{EStdKeyNkpAsterisk, EStdKeyNkpAsterisk},
	{EStdKeySliderDown, EStdKeySliderUp},
	{EStdKeyIncVolume, EStdKeyDevice3},
	{EStdKeyApplication0, EStdKeyApplication3},
	{EStdKeyYes, EStdKeyNo},
};

static const TUint16 KKeyCodes[] = {
	EKeyBackspace,
	EKeyLeftArrow, EKeyRightArrow, EKeyUpArrow, EKeyDownArrow,
	'0', '1', '2', '3', '4', '5', '6', '7', '8', '9',
	'#',
	'*',
#ifdef S60_KEYMAP
	// RM-170 AknCapServer captures EKeyDeviceA/B for flip open/close at F8DD087A.
	EKeyDeviceB, EKeyDeviceA,
	EKeyIncVolume, EKeyDecVolume, EKeyDevice0, EKeyDevice1, EKeyDevice2, EKeyDevice3,
#else
	EKeySliderDown, EKeySliderUp,
	EKeyIncVolume, EKeyDecVolume, EKeyDevice0, EKeyBackspace, EKeyDevice2, EKeyEnter,
#endif
	EKeyApplication0, EKeyApplication1, EKeyApplication2, EKeyApplication3,
	EKeyYes, EKeyNo,
};

static const SConvSubTable KConvSubTable = {
	&KKeyCodes[0],
	{ARRAY_LENGTH(KScanCodeBlocks), &KScanCodeBlocks[0]}
};

static const SConvSubTable* const KConvSubTables[] = {&KConvSubTable};

static const SConvTableNode KConvTableNodes[] = {
	{{0, 0}, ARRAY_LENGTH(KConvSubTables), &KConvSubTables[0]},
};

static const SConvTable KConvTable = {ARRAY_LENGTH(KConvTableNodes), &KConvTableNodes[0]};

static const SScanCodeBlockList KKeypadScanCodes = {0, NULL};

#ifdef S60_KEYMAP
static const TUint16 KNonAutorepeatKeyCodes[] = {EKeyDevice4, EKeyDevice5, EKeyLeftCtrl};
#else
static const TUint16 KNonAutorepeatKeyCodes[] = {EKeyYes, EKeyNo, EKeyDevice0, EKeyEnter};
#endif

static const SKeyCodeList KNonAutorepeatKeyCodeList = {
	ARRAY_LENGTH(KNonAutorepeatKeyCodes), &KNonAutorepeatKeyCodes[0]
};

static const SFuncTableEntry KDefaultTable[] = {
	{{EModifierKeyUp, EModifierKeyUp}, {EKeyNull, EAnyKey}, {EStateUnchanged, EDoNothing, 0}},
	{{0, 0}, {EKeyNull, EAnyModifierKey}, {EStateUnchanged, EDoNothing, 0}},
	{{0, 0}, {EKeyNull, EAnyKey}, {EStateNormal, EDoNothing, 0}},
};

static const SFuncTableEntry KNormalStateTable[] = {
	{{EModifierKeyUp, EModifierKeyUp}, {EKeyNull, EAnyKey}, {EStateUnchanged, EDoNothing, 0}},
	{{0, 0}, {EKeyNull, EAnyKey}, {EStateUnchanged, EPassKeyThru, 0}},
};

static const SFuncTable KStateFuncTables[] = {
	{0, NULL}, {0, NULL}, {0, NULL}, {0, NULL}, {0, NULL}, {0, NULL}, {0, NULL}, {0, NULL}, {0, NULL}, {0, NULL},
	{ARRAY_LENGTH(KNormalStateTable), &KNormalStateTable[0]},
};
__ASSERT_COMPILE(ARRAY_LENGTH(KStateFuncTables) == EStateNormal + 1);

static const SFuncTables KFuncTables = {
	{ARRAY_LENGTH(KDefaultTable), &KDefaultTable[0]},
	{0, NULL},
	ARRAY_LENGTH(KStateFuncTables),
	&KStateFuncTables[0]
};

EXPORT_C void KeyDataSettings(
	TRadix& aRadix,
	TCtrlDigitsTermination& aCtrlDigitsTermination,
	TInt& aDefaultCtrlDigitsMaxCount,
	TInt& aMaximumCtrlDigitsMaxCount
) {
	aRadix = EDecimal;
	aCtrlDigitsTermination = ETerminationByCtrlUp;
	aDefaultCtrlDigitsMaxCount = 3;
	aMaximumCtrlDigitsMaxCount = 10;
}

EXPORT_C void KeyDataFuncTable(SFuncTables& aFuncTables) {
	aFuncTables = KFuncTables;
}

EXPORT_C void KeyDataConvTable(
	SConvTable& aConvTable,
	TUint& aConvTableFirstScanCode,
	TUint& aConvTableLastScanCode,
	SScanCodeBlockList& aKeypadScanCode,
	SKeyCodeList& aNonAutorepKeyCodes
) {
	aConvTable = KConvTable;
	aConvTableFirstScanCode = KScanCodeBlocks[0].firstScanCode;
	aConvTableLastScanCode = KScanCodeBlocks[ARRAY_LENGTH(KScanCodeBlocks) - 1].lastScanCode;
	aKeypadScanCode = KKeypadScanCodes;
	aNonAutorepKeyCodes = KNonAutorepeatKeyCodeList;
}
