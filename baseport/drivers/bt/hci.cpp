#include <e32debug.h>
#include "hci.h"
#include "wire.h"

CHci::CHci(MHciObserver& aObserver) : iObserver(aObserver), iSetup(*this, iPort),
	iWriter(*this, iPort), iReader(*this, iPort, aObserver), iServer(*this) {
}

CHci::~CHci() {
	Stop(KErrCancel, EFalse);
}

void CHci::ConstructL() {
	iSetup.ConstructL();
	iWriter.ConstructL();
	iServer.StartL(KServerName);
}

TInt CHci::Send(CCommand& aCommand) {
	aCommand.iPacket[_FOFF(TCommandHeader, iLength)] = aCommand.iPacket.Length() - sizeof(TCommandHeader);
	return iWriter.Send(aCommand.iPacket);
}

TInt CHci::SendAcl(const CDataFrame& aFrame) {
	return iWriter.Send(aFrame.iPacket);
}

TInt CHci::SendSco(const CDataFrame& aFrame) {
	return iWriter.Send(aFrame.iPacket);
}

TBool CHci::IsPowered() const {
	return iPowered;
}

void CHci::SetPower(const RMessage2& aMessage, TBool aOn, TBool aRestart) {
	if (!aOn || aRestart) {
		TInt r = Stop(KErrCancel, ETrue);
		if (!aOn || r != KErrNone) {
			aMessage.Complete(r);
			return;
		}
	}
	if (IsPowered()) {
		aMessage.Complete(KErrNone);
		return;
	}
	if (!iStartup.IsNull()) {
		aMessage.Complete(KErrInUse);
		return;
	}

	iStartup = aMessage;
	TRAPD(r, iSetup.StartL());
	if (r != KErrNone)
		Stop(r, EFalse);
}

void CHci::ControllerReady() {
	RMessage2 request = iStartup;
	iStartup = RMessage2();
	iPowered = ETrue;
	iReader.Start();
	iObserver.Power(EControllerOn);
	iObserver.Credits(1);
	iObserver.Channels(ECommandChannel | EAclChannel | EScoChannel);
	iServer.Notify(EControllerOn);
	request.Complete(KErrNone);
}

void CHci::TransportFailed(TInt aError) {
	RDebug::Printf("HCI transport error %d", aError);
	TBool powered = IsPowered();
	Stop(aError, powered);
	if (powered)
		iObserver.HardwareError(0);
}

TInt CHci::Stop(TInt aError, TBool aNotify) {
	TBool powered = IsPowered();
	iPowered = EFalse;
	iReader.Cancel();
	iWriter.Stop();
	TInt r = iSetup.Stop();
	if (!iStartup.IsNull())
		iStartup.Complete(aError);
	if (powered && aNotify) {
		iObserver.Channels(0);
		iObserver.Power(EControllerOff);
		iServer.Notify(EControllerOff);
	}
	return r;
}

class CHciFactory : public MHciFactory {
public:
	TVersion Version() const {
		return TVersion(2, 0, 1);
	}

	CCommands* NewHciL(MHciObserver& aObserver, TAny*) {
		CHci* hci = new(ELeave) CHci(aObserver);
		CleanupStack::PushL(hci);
		hci->ConstructL();
		CleanupStack::Pop(hci);
		return hci;
	}

	CCommand* NewCommandL(TUint aOpcode) {
		return new(ELeave) CCommand(aOpcode);
	}

	CDataFrame* NewAclL(TInt aSize) {
		return CDataFrame::NewL(EAcl, aSize);
	}

	CDataFrame* NewScoL(TInt aSize) {
		return CDataFrame::NewL(ESco, aSize);
	}
};

extern "C" EXPORT_C MHciFactory* NewHciFactoryL() {
	return new(ELeave) CHciFactory;
}
