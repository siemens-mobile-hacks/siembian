#include "hci.h"

class CPowerSession : public CSession2 {
public:
	~CPowerSession() {
		Notify(KErrCancel);
	}

	void Notify(TInt aState) {
		if (!iPending.IsNull())
			iPending.Complete(aState);
	}

private:
	void ServiceL(const RMessage2& aMessage);
	RMessage2 iPending;
};

CPowerServer::CPowerServer(CHci& aHci) : CServer2(EPriorityStandard), iHci(aHci) {
}

void CPowerServer::Notify(TPowerState aState) {
	iSessionIter.SetToFirst();
	while (CSession2* session = iSessionIter++)
		static_cast<CPowerSession*>(session)->Notify(aState);
}

CSession2* CPowerServer::NewSessionL(const TVersion&, const RMessage2&) const {
	return new(ELeave) CPowerSession;
}

void CPowerSession::ServiceL(const RMessage2& aMessage) {
	CHci& hci = static_cast<const CPowerServer*>(Server())->iHci;
	TInt r = KErrNone;
	switch (aMessage.Function()) {
		case ESetPower:
			return hci.SetPower(aMessage, aMessage.Int0() != 0, EFalse);
		case EGetPower: {
			TPckgBuf<TInt> power(hci.IsPowered());
			aMessage.WriteL(0, power);
			break;
		}
		case ENotifyPower:
			if (!iPending.IsNull())
				User::Leave(KErrInUse);
			iPending = aMessage;
			return;
		case ECancelNotify:
			Notify(KErrCancel);
			break;
		case ERestart:
			return hci.SetPower(aMessage, ETrue, ETrue);
		default:
			r = KErrNotSupported;
	}
	aMessage.Complete(r);
}

extern "C" {
	EXPORT_C TInt RestartController(RHciPower& aSession) {
		return aSession.SendReceive(ERestart);
	}

	EXPORT_C TInt GetPower(RHciPower& aSession, TDes8* const& aPower) {
		return aSession.SendReceive(EGetPower, TIpcArgs(aPower));
	}

	EXPORT_C TInt SetPower(RHciPower& aSession, TInt aPower) {
		return aSession.SendReceive(ESetPower, TIpcArgs(aPower));
	}

	EXPORT_C void NotifyPower(RHciPower& aSession, TRequestStatus& aStatus) {
		aSession.SendReceive(ENotifyPower, aStatus);
	}

	EXPORT_C TInt CancelPower(RHciPower& aSession) {
		return aSession.SendReceive(ECancelNotify);
	}

	EXPORT_C TInt ConnectPower(RHciPower& aSession) {
		return aSession.Connect();
	}

	EXPORT_C void InitPower(RHciPower* aSession) {
		new(aSession) RHciPower;
	}

	EXPORT_C void InitPowerAlias(RHciPower* aSession) __attribute__((alias("InitPower"), nothrow));

	EXPORT_C TVersion PowerVersion() {
		return TVersion(1, 0, 1);
	}
}
