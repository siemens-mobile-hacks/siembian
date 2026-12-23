#include <e32debug.h>
#include "../../isi/test/isc.h"
#include "mdaif_test.h"

_LIT8(KStream, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x01\x32\x00\x00\x00\x02\x00\x01\x00\x03\x02\x00\x00\x02\x00\x00");
_LIT8(KReply, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x01\x33\x00\x00\x00\x00\x02\x00");
_LIT8(KWrite, "\x00\x00\x6c\xf3\x12\x00\x00\x25\x03\x34\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x02\x00\x00\x00");
_LIT8(KDone, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\x35\x00\x00\x00\x00\x00\x00");

_LIT(KOwner, "owner");

static TInt RunOwner() {
	RIscTest isc;
	TInt r = isc.Open(37);
	if (r == KErrNone)
		r = isc.Exchange(KStream, KReply);
	if (r == KErrNone)
		r = isc.Exchange(KWrite, KDone);
	if (r == KErrNone)
		RProcess().Kill(KErrCancel);
	isc.Close();
	return r;
}

static TInt CheckOwnerExit() {
	RProcess child;
	TInt r = child.Create(_L("Z:\\sys\\bin\\eshell.exe"), KOwner);
	if (r != KErrNone)
		return r;
	TRequestStatus exited;
	child.Logon(exited);
	child.Resume();
	User::WaitForRequest(exited);
	TBool killed = child.ExitType() == EExitKill && exited.Int() == KErrCancel;
	child.Close();
	return killed ? KErrNone : KErrCorrupt;
}

static TInt Check(RMdaifTest& aDriver, RIscTest& aIsc, RIscTest& aAccessory) {
	_LIT(KFile, "AAMdaifDriver.ldd");
	TInt r = User::LoadLogicalDevice(KFile);
	if (r != KErrNone && r != KErrAlreadyExists)
		return r;
	r = aDriver.Open();
	if (r != KErrNone)
		return r;
	r = aIsc.Open(37);
	if (r != KErrNone)
		return r;
	_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
	_LIT8(KOpened, "\x00\x6c\x00\x0b\x06\x00\x25\x00\x00\x01\x01\x00");
	_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
		"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");
	_LIT8(KWritten, "\x00\x6c\x00\x0b\x0a\x00\x25\x00\x00\x15\x00\x00\x00\x00\x00\x00");
	_LIT8(KSpeaker, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
		"\x03\x08\x02\x00\x00\x05\x00\x00\x00\x00\x00\x00");
	if (aIsc.Exchange(KOpen, KOpened) != KErrNone || aIsc.Exchange(KSpeaker, KWritten) != KErrNone ||
		aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 1;
	TBuf8<24> stream(KStream);
	TUint8* address = NULL;
	TMap map = { 0x10000000, 7680, &address, 1 };
	if (aDriver.DoControl(2, &map) != KErrNone)
		return 2;
	_LIT8(KRejected, "\x00\x6c\x00\xf3\x0a\x00\x25\x00\x03\xf0\x01\x34\x00\x00\x00\x00");
	_LIT8(KEvents, "\x1c\x2f");
	_LIT8(KInserted, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x00\x2f\x01\x01\x00\x00\x00\x00");
	_LIT8(KRemoved, "\x00\x6c\x00\x1c\x0a\x00\x18\x00\x00\x2f\xff\xff\x00\x00\x00\x00");
	if (aAccessory.Open(24) != KErrNone || aAccessory.Subscribe(KEvents) != KErrNone)
		return 3;
	_LIT8(KRoute, "\x00\x00\x6c\xf3\x0e\x00\x00\x25\x01\x3f\x00\x04\x00\x01\x00\x0a\x00\xff\x00\x00");
	_LIT8(KClear, "\x00\x00\x6c\xf3\x0a\x00\x00\x25\x01\x3f\x00\xff\x00\x00\x00\x00");
	_LIT8(KRouted, "\x00\x6c\x00\xf3\x06\x00\x25\x00\x01\x40\x00\x00");
	_LIT8(KReadEnable, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x01\x11\x05\x08");
	_LIT8(KDisabled, "\x00\x6c\x00\x0b\x0e\x00\x25\x00\x01\x12\x05\x01\x02\x08\x08\x00\x00\x00\x00\x00");
	TBuf8<20> enabled(KDisabled);
	enabled[17] = 1;
	if (aIsc.Exchange(KRoute, KRouted) != KErrNone || aIsc.Exchange(KReadEnable, KDisabled) != KErrNone)
		return 18;
	if (aIsc.Exchange(KEnable, KWritten) != KErrNone || aIsc.Exchange(KReadEnable, enabled) != KErrNone)
		return 19;
	TBuf8<12> read(KReadEnable);
	read[7] = enabled[6] = 24;
	TBuf8<28> disable(KEnable);
	disable[21] = 0;
	if (aIsc.Exchange(disable, KWritten) != KErrNone || aAccessory.Exchange(read, enabled) != KErrNone)
		return 20;
	enabled[6] = 37;
	if (aIsc.Exchange(KClear, KRouted) != KErrNone || aIsc.Exchange(KReadEnable, enabled) != KErrNone)
		return 21;
	Mem::Fill(address, 7680, 1);
	TBuf8<28> quieter(KSpeaker);
	quieter[21] = 3;
	if (aIsc.Exchange(stream, KReply) != KErrNone || aIsc.Exchange(quieter, KWritten) != KErrNone)
		return 4;
	RDebug::Print(_L("Hotplug insert"));
	if (aIsc.Send(KWrite) != KErrNone || aAccessory.Receive(KInserted) != KErrNone)
		return 5;
	TBuf8<16> reply;
	if (aIsc.ReceiveFrame(reply) != KErrNone || (reply != KRejected && reply != KDone))
		return 6;
	RDebug::Print(_L("Hotplug pending write rejected %d"), reply == KRejected);
	if (aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 7;
	if (aIsc.Exchange(KSpeaker, KWritten) != KErrNone || aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 8;
	if (aIsc.Exchange(stream, KReply) != KErrNone)
		return 9;
	for (TInt i = 0; i < 16; ++i)
		if (aIsc.Exchange(KWrite, KDone) != KErrNone)
			return 10;
	TBuf8<16> denied(KReply);
	denied[6] = 24;
	denied[13] = 1;
	if (aAccessory.Exchange(stream, denied) != KErrNone)
		return 27;
	TBuf8<24> stop(stream);
	stop[13] = 1;
	if (aAccessory.Exchange(stop, denied) != KErrNone)
		return 28;
	if (aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 29;
	RDebug::Print(_L("Hotplug swap"));
	if (aAccessory.Receive(KRemoved) != KErrNone || aAccessory.Receive(KInserted) != KErrNone)
		return 23;
	if (aIsc.Exchange(KWrite, KRejected) != KErrNone || aIsc.Exchange(KReadEnable, KDisabled) != KErrNone)
		return 24;
	if (aIsc.Exchange(KSpeaker, KWritten) != KErrNone || aIsc.Exchange(KEnable, KWritten) != KErrNone)
		return 25;
	if (aIsc.Exchange(stream, KReply) != KErrNone || aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 26;
	RDebug::Print(_L("Hotplug remove"));
	if (aAccessory.Receive(KRemoved) != KErrNone || aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 11;

	aDriver.Close();
	User::After(40000);
	TBuf8<16> failed(KReply);
	failed[13] = 1;
	if (aIsc.Exchange(stream, failed) != KErrNone)
		return 12;
	if (aDriver.Open() != KErrNone || aDriver.DoControl(2, &map) != KErrNone)
		return 13;
	if (aIsc.Exchange(stream, KReply) != KErrNone)
		return 14;
	aDriver.Close();
	User::After(40000);
	if (aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 15;
	if (aDriver.Open() != KErrNone || aDriver.DoControl(2, &map) != KErrNone)
		return 16;
	Mem::Fill(address, 7680, 1);
	aIsc.Close();
	r = CheckOwnerExit();
	if (r != KErrNone)
		return r;
	if (aIsc.Open(37) != KErrNone || aIsc.Exchange(KWrite, KRejected) != KErrNone)
		return 22;
	if (aIsc.Exchange(stream, KReply) != KErrNone || aIsc.Exchange(KWrite, KDone) != KErrNone)
		return 17;
	stream[13] = 1;
	return aIsc.Exchange(stream, KReply);
}

GLDEF_C TInt E32Main() {
	TBuf<16> command;
	if (User::CommandLineLength() <= command.MaxLength())
		User::CommandLine(command);
	if (command == KOwner)
		return RunOwner();
	RMdaifTest driver;
	RIscTest isc;
	RIscTest accessory;
	TInt r = Check(driver, isc, accessory);
	accessory.Close();
	isc.Close();
	driver.Close();
	RDebug::Print(_L("Hotplug regression result %d"), r);
	return r;
}
