#ifndef SIMBA_AUDIO_CHANNEL_H
#define SIMBA_AUDIO_CHANNEL_H

#include <e32base.h>

_LIT8(KOpen, "\x00\x00\x6c\x0b\x06\x00\x00\x25\x00\x00\x01\x00");
_LIT8(KVolume, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x04\x00\x00\x00\x01"
	"\x03\x08\x02\x00\x00\x00\x00\x00\x00\x00\x00\x00");
_LIT8(KEnable, "\x00\x00\x6c\x0b\x16\x00\x00\x25\x00\x14\x01\x05\x00\x00\x00\x01"
	"\x03\x08\x08\x00\x00\x01\x00\x00\x00\x00\x00\x00");

class RAudioChannel : public RBusLogicalChannel {
public:
	using RBusLogicalChannel::DoControl;
	TInt Open(const TDesC& aName, const TVersion& aVersion, TInt aUnit) {
		return DoCreate(aName, aVersion, aUnit, NULL, NULL, EOwnerThread);
	}
};

class RAudioIsc : public RAudioChannel {
public:
	void AttachL(TInt aChannel) {
		_LIT(KIsc, "IscDriverExtension");
		User::LeaveIfError(Open(KIsc, TVersion(0, 0, 0), aChannel - 32));
		CleanupClosePushL(*this);
		TRequestStatus status = KRequestPending;
		TAny* args[] = { &status, reinterpret_cast<TAny*>(aChannel), NULL };
		User::LeaveIfError(DoControl(EAttach, args));
		User::WaitForRequest(status);
		User::LeaveIfError(status.Int());
		CleanupStack::Pop(this);
	}
	void ReceiveL(TRequestStatus& aStatus, const TDesC8* aPacket = NULL) {
		if (aPacket)
			User::LeaveIfError(DoControl(ESend, &aPacket));
		iReply.Zero();
		aStatus = KRequestPending;
		TAny* args[] = { &aStatus, &iReply, &iNeeded };
		User::LeaveIfError(DoControl(EReceive, args));
	}
	enum TIscControl { EAttach = 1, EReceive = 4, ESend = 17, ECancelReceive = 33 };
	TBuf8<64> iReply;
private:
	TPckgBuf<TUint16> iNeeded;
};

#endif
