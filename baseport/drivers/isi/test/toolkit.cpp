#include <kernel/kern_priv.h>
#include "../simcard.h"

static TInt TestToolkit(TSimCard& aCard) {
	_LIT8(KProfile, "\x09\x00\x01\x20");
	_LIT8(KMenu, "\xd0\x1d\x81\x03\x01\x25\x00\x82\x02\x81\x82\x85\x0b" "Virtual SIM" "\x8f\x05\x01" "Info");
	_LIT8(KMenuResponse, "\x81\x03\x01\x25\x00\x82\x02\x82\x81\x83\x01\x00");
	_LIT8(KDisplay, "\x81\x03\x02\x21\x80\x82\x02\x81\x02\x8d");
	_LIT8(KDisplayResponse, "\x81\x03\x02\x21\x80\x82\x02\x82\x81\x83\x01\x00");

	TBuf8<256> command;
	if (aCard.Fetch(command) != KErrNotReady || aCard.TerminalProfile(KProfile))
		return 1;
	TBuf8<KSimSmsSize> record;
	TBuf8<KSimSmsSize> erased;
	erased.Fill(0xFF, KSimSmsSize);
	erased[0] = 0;
	if (aCard.SelectRecords(ESms) != 20 || aCard.ReadRecord(1, record) || record != erased)
		return 2;
	TBuf8<30> shortBuffer;
	if (aCard.Fetch(shortBuffer) != KErrOverflow || aCard.Fetch(command) || command != KMenu)
		return 3;
	aCard.iServices.Zero();
	if (aCard.TerminalResponse(KMenuResponse) || aCard.Fetch(command) != KErrNotReady)
		return 4;
	if (aCard.MenuSelection(1, EFalse) != KErrNotSupported || aCard.RefreshFiles())
		return 8;
	if (aCard.MenuSelection(1, EFalse) || aCard.Fetch(command))
		return 5;
	if (command.Length() < 15 || command[0] != 0xD0 || command[1] != command.Length() - 2 ||
		command.Mid(2, KDisplay().Length()) != KDisplay || command[12] != command.Length() - 13 || command[13] != 4)
		return 6;
	if (aCard.TerminalResponse(KDisplayResponse) || aCard.Fetch(command) != KErrNotReady)
		return 7;
	return KErrNone;
}

DECLARE_STANDARD_EXTENSION() {
	TSimCard* card = new TSimCard;
	if (!card)
		return KErrNoMemory;
	TInt r = card->Open();
	if (r == KErrNone) {
		r = TestToolkit(*card);
		card->Close();
	}
	delete card;
	Kern::Printf("SIM toolkit regression result %d", r);
	return r;
}
